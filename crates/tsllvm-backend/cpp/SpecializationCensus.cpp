// `--print specialization`: what the LLVM pipeline did to each call the
// lowered program makes into the runtime. See
// research/measurements.md#specialization-census.
//
// Before the runtime is linked, every call in a program definition gets a
// site number in `!tsllvm.census` metadata. Instruction cloning keeps the
// metadata, so after optimization each surviving copy still names its site.
// A site with no surviving copy was inlined or deleted. A site whose copies
// all sit behind a cold edge (guard miss or exception path) is reported as
// cold. The rest are general, with the reason LLVM gives (from inliner
// remarks) or the structural reason (indirect, no body, noinline).
// Calls that runtime bodies make are tagged as well, so calls that inlining
// copied into program code are reported as residual work per callee.
// Optimization remarks of every pass are counted for program functions.
#include "SpecializationCensus.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Analysis/BranchProbabilityInfo.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DiagnosticHandler.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Metadata.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace tsllvm::backend {
namespace {

constexpr llvm::StringLiteral ProgramAttr = "tsllvm-census-program";
constexpr llvm::StringLiteral SiteKind = "tsllvm.census";
constexpr llvm::StringLiteral RuntimeKind = "tsllvm.census.runtime";

const llvm::Function *calleeOf(const llvm::CallBase &call) {
  return llvm::dyn_cast<llvm::Function>(
      call.getCalledOperand()->stripPointerCasts());
}

// Numbers vary per site; drop them so reasons aggregate.
std::string normalize(llvm::StringRef text) {
  std::string out;
  bool digits = false;
  for (char c : text) {
    if (c >= '0' && c <= '9') {
      if (!digits)
        out += 'N';
      digits = true;
      continue;
    }
    digits = false;
    out += c;
  }
  if (out.size() > 160)
    out.resize(160);
  return out;
}

std::string memoryClass(const llvm::Function &fn) {
  llvm::MemoryEffects effects = fn.getMemoryEffects();
  if (effects.doesNotAccessMemory())
    return "none";
  if (effects.onlyAccessesArgPointees())
    return effects.onlyReadsMemory() ? "argmem-read" : "argmem";
  if (effects.onlyReadsMemory())
    return "read";
  if (effects.onlyAccessesInaccessibleOrArgMem())
    return "inaccessible-or-argmem";
  return "any";
}

} // namespace

struct SpecializationCensus::State {
  struct Site {
    std::string callee;
    std::string caller;
    bool indirect = false;
    bool body = false; // the callee had a definition before optimization
    unsigned size = 0; // its instruction count before optimization
  };
  struct Remarks {
    unsigned passed = 0, missed = 0, analysis = 0;
    std::map<std::string, unsigned> reasons;
  };
  std::vector<Site> sites;
  llvm::StringSet<> inlined;    // callees inlined at least once
  llvm::StringSet<> entryNames; // runtime entry points the program calls
  // Last missed-inline reason per (caller, callee) and per callee.
  std::map<std::pair<std::string, std::string>, std::string> pairReason;
  std::map<std::string, std::string> calleeReason;
  std::map<std::string, Remarks> remarks;
  unsigned programFunctions = 0;
};

namespace {

class CensusHandler final : public llvm::DiagnosticHandler {
  SpecializationCensus::State &state;

public:
  explicit CensusHandler(SpecializationCensus::State &state) : state(state) {}
  bool isAnalysisRemarkEnabled(llvm::StringRef) const override { return true; }
  bool isMissedOptRemarkEnabled(llvm::StringRef) const override { return true; }
  bool isPassedOptRemarkEnabled(llvm::StringRef) const override { return true; }
  bool isAnyRemarkEnabled() const override { return true; }

  bool handleDiagnostics(const llvm::DiagnosticInfo &info) override {
    auto *remark = llvm::dyn_cast<llvm::DiagnosticInfoIROptimization>(&info);
    if (!remark)
      return false;
    llvm::StringRef pass = remark->getPassName();
    std::string callee, caller, reason;
    for (const auto &arg : remark->getArgs()) {
      if (arg.Key == "Callee")
        callee = arg.Val;
      else if (arg.Key == "Caller")
        caller = arg.Val;
      else if (arg.Key == "Reason")
        reason = arg.Val;
    }
    if (pass == "inline") {
      if (remark->isPassed())
        state.inlined.insert(callee);
      else if (remark->isMissed() && !callee.empty()) {
        std::string why = remark->getRemarkName().str();
        if (!reason.empty())
          why += ": " + reason;
        why = normalize(why);
        state.pairReason[{caller, callee}] = why;
        state.calleeReason[callee] = why;
      }
    }
    const llvm::Function &fn = remark->getFunction();
    if (!fn.hasFnAttribute(ProgramAttr))
      return true;
    auto &entry = state.remarks[pass.str()];
    if (remark->isPassed())
      ++entry.passed;
    else if (remark->isMissed())
      ++entry.missed;
    else
      ++entry.analysis;
    if (!remark->isPassed() && pass != "inline") {
      std::string message =
          remark->getRemarkName().str() + ": " + normalize(remark->getMsg());
      ++entry.reasons[message];
    }
    return true;
  }
};

} // namespace

SpecializationCensus::SpecializationCensus() : state(new State) {}
SpecializationCensus::~SpecializationCensus() = default;

void SpecializationCensus::tagProgram(llvm::Module &program) {
  auto &ctx = program.getContext();
  unsigned kind = ctx.getMDKindID(SiteKind);
  auto *i32 = llvm::Type::getInt32Ty(ctx);
  for (llvm::Function &fn : program) {
    if (fn.isDeclaration())
      continue;
    fn.addFnAttr(ProgramAttr);
    ++state->programFunctions;
    for (llvm::Instruction &inst : llvm::instructions(fn)) {
      auto *call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if (!call)
        continue;
      const llvm::Function *callee = calleeOf(*call);
      if (callee && (callee->isIntrinsic() || !callee->isDeclaration()))
        continue; // program-internal calls are not runtime entry points
      State::Site site;
      site.indirect = !callee;
      site.callee = callee ? callee->getName().str() : "(indirect)";
      site.caller = fn.getName().str();
      if (callee)
        state->entryNames.insert(site.callee);
      inst.setMetadata(
          kind, llvm::MDNode::get(
                    ctx, llvm::ConstantAsMetadata::get(llvm::ConstantInt::get(
                             i32, state->sites.size()))));
      state->sites.push_back(std::move(site));
    }
  }
}

void SpecializationCensus::tagLinked(llvm::Module &mod) {
  auto &ctx = mod.getContext();
  unsigned kind = ctx.getMDKindID(RuntimeKind);
  llvm::StringMap<unsigned> sizes;
  for (llvm::Function &fn : mod) {
    if (fn.isDeclaration())
      continue;
    sizes[fn.getName()] = fn.getInstructionCount();
    if (fn.hasFnAttribute(ProgramAttr))
      continue;
    auto *owner =
        llvm::MDNode::get(ctx, llvm::MDString::get(ctx, fn.getName()));
    for (llvm::Instruction &inst : llvm::instructions(fn))
      if (auto *call = llvm::dyn_cast<llvm::CallBase>(&inst)) {
        const llvm::Function *callee = calleeOf(*call);
        if (!callee || !callee->isIntrinsic())
          inst.setMetadata(kind, owner);
      }
  }
  for (State::Site &site : state->sites) {
    auto it = sizes.find(site.callee);
    site.body = it != sizes.end();
    site.size = site.body ? it->second : 0;
  }
}

std::unique_ptr<llvm::DiagnosticHandler> SpecializationCensus::handler() {
  return std::make_unique<CensusHandler>(*state);
}

void SpecializationCensus::report(llvm::Module &mod, llvm::raw_ostream &os) {
  auto &ctx = mod.getContext();
  unsigned siteKind = ctx.getMDKindID(SiteKind);
  unsigned runtimeKind = ctx.getMDKindID(RuntimeKind);
  struct Copies {
    unsigned hot = 0, cold = 0;
    std::string blocker;
    bool constant = false; // a hot copy's arguments are all constants
  };
  auto allConstant = [](const llvm::CallBase &call) {
    return call.arg_size() &&
           llvm::all_of(call.args(), [](const llvm::Use &arg) {
             return llvm::isa<llvm::Constant>(arg.get());
           });
  };
  std::vector<Copies> copies(state->sites.size());
  std::map<std::string, unsigned> residual; // callee -> hot residual calls
  std::map<std::string, std::string> residualMemory;
  // Calls that may write memory inside loops of program code: what LICM and
  // GVN must assume clobbers every load in the loop (#1068).
  std::map<std::string, unsigned> loopClobbers;
  // Calls a pass rebuilt without the site tag, by callee name. Dead-argument
  // elimination and argument promotion replace every call to a function whose
  // signature they change, keeping its name; those sites still exist. A
  // rebuilt call inside an inlined runtime body can be taken for a program
  // site, which errs toward general.
  std::map<std::string, std::vector<Copies>> retagged;
  unsigned untagged = 0;

  auto blockerOf = [&](const llvm::CallBase &call,
                       const llvm::Function &in) -> std::string {
    const llvm::Function *callee = calleeOf(call);
    if (!callee)
      return "indirect call";
    if (callee->isDeclaration())
      return "no body (opaque declaration)";
    if (call.isNoInline() || callee->hasFnAttribute(llvm::Attribute::NoInline))
      return callee->hasFnAttribute(llvm::Attribute::Cold) ? "noinline (cold)"
                                                           : "noinline";
    std::string name = callee->getName().str();
    auto pair = state->pairReason.find({in.getName().str(), name});
    if (pair != state->pairReason.end())
      return "inliner: " + pair->second;
    auto any = state->calleeReason.find(name);
    if (any != state->calleeReason.end())
      return "inliner: " + any->second;
    return "inliner: no decision recorded";
  };

  for (llvm::Function &fn : mod) {
    if (fn.isDeclaration())
      continue;
    const bool program = fn.hasFnAttribute(ProgramAttr);
    std::unique_ptr<llvm::DominatorTree> dt;
    std::unique_ptr<llvm::LoopInfo> li;
    std::unique_ptr<llvm::BranchProbabilityInfo> bpi;
    auto cold = [&](const llvm::BasicBlock *block) {
      if (!bpi) {
        dt = std::make_unique<llvm::DominatorTree>(fn);
        li = std::make_unique<llvm::LoopInfo>(*dt);
        bpi = std::make_unique<llvm::BranchProbabilityInfo>(fn, *li);
      }
      // Cold when some dominator is entered only through edges taken less
      // than 1% of the time: the miss side of a guard or an exception path.
      const auto threshold = llvm::BranchProbability(1, 100);
      for (auto *node = dt->getNode(block); node; node = node->getIDom()) {
        const llvm::BasicBlock *dom = node->getBlock();
        if (dom->isEntryBlock())
          return false;
        bool allCold = true;
        for (const llvm::BasicBlock *pred : llvm::predecessors(dom))
          if (bpi->getEdgeProbability(pred, dom) >= threshold) {
            allCold = false;
            break;
          }
        if (allCold && !llvm::pred_empty(dom))
          return true;
      }
      return false;
    };
    for (llvm::Instruction &inst : llvm::instructions(fn)) {
      auto *call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if (!call)
        continue;
      if (auto *md = inst.getMetadata(siteKind)) {
        auto *id = llvm::mdconst::extract<llvm::ConstantInt>(md->getOperand(0));
        Copies &c = copies[id->getZExtValue()];
        if (cold(inst.getParent())) {
          ++c.cold;
        } else {
          ++c.hot;
          if (c.blocker.empty()) {
            c.blocker = blockerOf(*call, fn);
            c.constant = allConstant(*call);
          }
        }
        continue;
      }
      if (!program)
        continue;
      const llvm::Function *callee = calleeOf(*call);
      if (callee && callee->isIntrinsic())
        continue;
      if (call->mayWriteToMemory() && !cold(inst.getParent()) &&
          li->getLoopFor(inst.getParent()))
        ++loopClobbers[callee ? callee->getName().str() : "(indirect)"];
      if (inst.getMetadata(runtimeKind)) {
        if (!cold(inst.getParent())) {
          std::string name = callee ? callee->getName().str() : "(indirect)";
          ++residual[name];
          if (callee)
            residualMemory[name] = memoryClass(*callee);
        }
      } else if (callee && state->entryNames.contains(callee->getName())) {
        Copies c;
        if (cold(inst.getParent()))
          c.cold = 1;
        else {
          c.hot = 1;
          c.blocker = blockerOf(*call, fn);
          c.constant = allConstant(*call);
        }
        retagged[callee->getName().str()].push_back(std::move(c));
      } else {
        ++untagged; // created by a pass, or merged copies lost the tag
      }
    }
  }

  struct Entry {
    unsigned sites = 0, inlined = 0, removed = 0, cold = 0, general = 0;
    unsigned constant = 0; // general sites whose arguments are all constants
    bool body = false;
    unsigned size = 0;
    std::map<std::string, unsigned> blockers;
  };
  std::map<std::string, Entry> entries;
  unsigned totals[4] = {0, 0, 0, 0};
  std::map<std::string, unsigned> blockerTotals;
  for (size_t i = 0; i < state->sites.size(); ++i) {
    const State::Site &site = state->sites[i];
    Entry &e = entries[site.callee];
    ++e.sites;
    e.body = site.body;
    e.size = site.size;
    Copies c = copies[i];
    if (!c.hot && !c.cold) {
      // A site with no tagged copy takes one rebuilt call to its callee, hot
      // ones first, so a call that survives is never counted as gone.
      auto &left = retagged[site.callee];
      auto hot = llvm::find_if(left, [](const Copies &x) { return x.hot; });
      auto pick = hot != left.end() ? hot : left.begin();
      if (pick != left.end()) {
        c = *pick;
        left.erase(pick);
      }
    }
    if (c.hot) {
      ++e.general;
      if (c.constant)
        ++e.constant;
      ++totals[3];
      ++e.blockers[c.blocker];
      ++blockerTotals[c.blocker];
    } else if (c.cold) {
      ++e.cold;
      ++totals[2];
    } else if (state->inlined.contains(site.callee)) {
      ++e.inlined;
      ++totals[0];
    } else {
      ++e.removed;
      ++totals[1];
    }
  }

  llvm::json::OStream json(os);
  os << "tsllvm specialization ";
  json.object([&] {
    json.attribute("programFunctions", state->programFunctions);
    json.attribute("sites", static_cast<int64_t>(state->sites.size()));
    json.attribute("inlined", totals[0]);
    json.attribute("removed", totals[1]);
    json.attribute("cold", totals[2]);
    json.attribute("general", totals[3]);
    json.attribute("untaggedCalls", untagged);
    json.attributeObject("blockers", [&] {
      for (auto &[name, count] : blockerTotals)
        json.attribute(name, count);
    });
    json.attributeArray("entries", [&] {
      for (auto &[name, e] : entries)
        json.object([&] {
          json.attribute("callee", name);
          json.attribute("sites", e.sites);
          json.attribute("inlined", e.inlined);
          json.attribute("removed", e.removed);
          json.attribute("cold", e.cold);
          json.attribute("general", e.general);
          json.attribute("constantArgs", e.constant);
          json.attribute("body", e.body);
          json.attribute("size", e.size);
          if (const llvm::Function *fn = mod.getFunction(name)) {
            json.attribute("memory", memoryClass(*fn));
            json.attribute("nounwind", fn->doesNotThrow());
            json.attribute("willreturn", fn->willReturn());
            json.attribute("nofree", fn->doesNotFreeMemory());
          }
          json.attributeObject("blockers", [&] {
            for (auto &[why, count] : e.blockers)
              json.attribute(why, count);
          });
        });
    });
    json.attributeArray("residual", [&] {
      for (auto &[name, count] : residual)
        json.object([&] {
          json.attribute("callee", name);
          json.attribute("calls", count);
          auto memory = residualMemory.find(name);
          if (memory != residualMemory.end())
            json.attribute("memory", memory->second);
        });
    });
    json.attributeArray("loopClobbers", [&] {
      for (auto &[name, count] : loopClobbers)
        json.object([&] {
          json.attribute("callee", name);
          json.attribute("calls", count);
          const llvm::Function *fn = mod.getFunction(name);
          if (!fn)
            return;
          json.attribute("memory", memoryClass(*fn));
          // What a body calls that LLVM cannot see through: why its inferred
          // effects are "any".
          std::set<std::string> opaque;
          for (const llvm::Instruction &inst : llvm::instructions(*fn))
            if (auto *call = llvm::dyn_cast<llvm::CallBase>(&inst)) {
              const llvm::Function *target = calleeOf(*call);
              if (!target)
                opaque.insert("(indirect)");
              else if (target->isDeclaration() && !target->isIntrinsic())
                opaque.insert(target->getName().str());
            }
          json.attributeArray("opaque", [&] {
            for (const std::string &name : opaque)
              json.value(name);
          });
        });
    });
    json.attributeObject("remarks", [&] {
      for (auto &[pass, r] : state->remarks)
        json.attributeObject(pass, [&] {
          json.attribute("passed", r.passed);
          json.attribute("missed", r.missed);
          json.attribute("analysis", r.analysis);
          json.attributeObject("reasons", [&] {
            for (auto &[why, count] : r.reasons)
              json.attribute(why, count);
          });
        });
    });
  });
  os << '\n';
}

} // namespace tsllvm::backend
