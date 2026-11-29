//! Exception edges and the completion saved while a finally block runs.

use std::collections::{HashMap, HashSet};

use super::*;
use crate::modules::builtins::Intrinsic;
use intrinsics::IntrinsicValues;

#[derive(Clone, PartialEq, Eq)]
pub(super) enum Completion {
    Jump { dest: String, depth: usize },
    Return,
    Throw,
}

pub(super) struct Finally {
    entry: String,
    resumes: Vec<Completion>,
}

/// A conservative, closed-world flow check for the Error objects that
/// console.log would inspect. Bindings and call signatures join all writes.
#[derive(Clone, PartialEq, Eq, Hash)]
pub(super) enum Flow {
    Value(usize, String),
    Binding(usize, SymbolId),
    Global(String),
    ModuleException(usize),
    ClassInspection,
    Property(Vec<u8>),
    AnyProperty,
    DynamicProperty,
    ArrayElement,
    Contents(usize),
    Argument(usize, usize),
    AllArguments(usize),
    Arguments(usize),
    Result(usize),
    Exception(usize, Option<String>),
    Saved(usize, String, usize),
}

#[derive(Clone, Copy, PartialEq, Eq, Hash)]
pub(super) enum Fact {
    Error,
    ErrorConstructor,
    ArrayConstructor,
    Array,
    Object(usize),
    ArgumentsObject,
    NestedError,
    Function(usize),
    Intrinsic(Intrinsic),
    Primitive,
}

#[derive(Clone)]
struct CallFlow {
    args: Vec<Flow>,
    result: Flow,
    exception: Flow,
    site: (usize, Span),
}

pub(super) struct ErrorFlow {
    pub(super) intrinsics: IntrinsicValues,
    pub(super) namespaces: std::collections::BTreeSet<namespaces::Namespace>,
    arities: Vec<usize>,
    edges: HashMap<Flow, Vec<Flow>>,
    calls: HashMap<Flow, Vec<CallFlow>>,
    facts: HashMap<Flow, HashSet<Fact>>,
    pending: Vec<(Flow, Fact)>,
    pub(super) module: usize,
    prints: Vec<(Flow, usize, Span)>,
    coercions: HashMap<Flow, Vec<Flow>>,
    property_writes: HashMap<Flow, Vec<Flow>>,
    property_copies: HashMap<Flow, Vec<Flow>>,
    argument_maps: HashMap<Flow, Vec<Flow>>,
    stack_reads: Vec<(Flow, usize, Span)>,
    array_prototypes: HashMap<Flow, Vec<Flow>>,
    array_iterators: Vec<(Flow, Flow, Vec<u8>, usize, Span)>,
    object_formats: Vec<(Flow, usize, Span)>,
    hidden_formats: Vec<(Flow, usize, Span)>,
    next_object: usize,
    detached: Vec<(Flow, usize, Span)>,
    requires_receiver: HashSet<usize>,
    uses_receiver: HashSet<usize>,
    builtin_receivers: Vec<(Flow, usize, Span)>,
}

impl ErrorFlow {
    pub(super) fn new(arities: Vec<usize>) -> Self {
        Self {
            intrinsics: IntrinsicValues::default(),
            namespaces: Default::default(),
            arities,
            module: 0,
            edges: HashMap::new(),
            calls: HashMap::new(),
            facts: HashMap::new(),
            pending: Vec::new(),
            prints: Vec::new(),
            coercions: HashMap::new(),
            property_writes: HashMap::new(),
            property_copies: HashMap::new(),
            argument_maps: HashMap::new(),
            stack_reads: Vec::new(),
            array_prototypes: HashMap::new(),
            array_iterators: Vec::new(),
            object_formats: Vec::new(),
            hidden_formats: Vec::new(),
            next_object: 0,
            detached: Vec::new(),
            requires_receiver: HashSet::new(),
            uses_receiver: HashSet::new(),
            builtin_receivers: Vec::new(),
        }
    }

    pub(super) fn seed(&mut self, value: Flow, fact: Fact) {
        self.pending.push((value, fact));
    }

    pub(super) fn connect(&mut self, from: Flow, to: Flow) {
        if let Some(facts) = self.facts.get(&from) {
            self.pending
                .extend(facts.iter().map(|&fact| (to.clone(), fact)));
        }
        self.edges.entry(from).or_default().push(to);
    }

    pub(super) fn add_functions(&mut self, arities: impl Iterator<Item = usize>) -> usize {
        let base = self.arities.len();
        self.arities.extend(arities);
        base
    }

    pub(super) fn print(&mut self, value: Flow, span: Span) {
        self.prints.push((value, self.module, span));
    }

    pub(super) fn object_format(&mut self, value: Flow, span: Span) {
        self.object_formats.push((value, self.module, span));
    }

    pub(super) fn hidden_format(&mut self, value: Flow, span: Span) {
        self.hidden_formats.push((value, self.module, span));
    }

    pub(super) fn new_object(&mut self, value: Flow) {
        let id = self.next_object;
        self.next_object += 1;
        self.seed(value, Fact::Object(id));
    }

    pub(super) fn write_property(
        &mut self,
        name: Option<&[u8]>,
        receiver: Option<Flow>,
        value: Flow,
    ) {
        self.connect(value.clone(), Flow::AnyProperty);
        let property = name.map_or(Flow::DynamicProperty, |name| Flow::Property(name.into()));
        self.connect(value.clone(), property);
        if let Some(receiver) = receiver {
            self.property_writes
                .entry(receiver)
                .or_default()
                .push(value);
        }
    }

    pub(super) fn copy_properties(&mut self, source: Flow, target: Flow) {
        self.property_copies.entry(source).or_default().push(target);
    }

    pub(super) fn map_argument(&mut self, object: Flow, binding: Flow) {
        self.argument_maps.entry(object).or_default().push(binding);
    }

    pub(super) fn write_array_element(&mut self, receiver: Flow, value: Flow) {
        self.connect(value.clone(), Flow::AnyProperty);
        self.connect(value.clone(), Flow::ArrayElement);
        self.property_writes
            .entry(receiver)
            .or_default()
            .push(value);
    }

    pub(super) fn read_property(
        &mut self,
        name: Option<&[u8]>,
        receiver: Flow,
        value: Flow,
        span: Span,
    ) {
        if let Some(name) = name {
            self.connect(Flow::Property(name.into()), value.clone());
            self.connect(Flow::DynamicProperty, value.clone());
            if std::str::from_utf8(name)
                .ok()
                .and_then(|name| name.parse::<u32>().ok().map(|index| (name, index)))
                .is_some_and(|(name, index)| index != u32::MAX && name == index.to_string())
            {
                self.connect(Flow::ArrayElement, value.clone());
            }
            if name == b"prototype" {
                self.array_prototypes
                    .entry(receiver.clone())
                    .or_default()
                    .push(value.clone());
            }
            if matches!(name, b"keys" | b"values" | b"entries") {
                self.array_iterators.push((
                    receiver.clone(),
                    value,
                    name.into(),
                    self.module,
                    span,
                ));
            }
            if name == b"stack" {
                self.stack_reads.push((receiver, self.module, span));
            }
        } else {
            self.connect(Flow::AnyProperty, value);
        }
    }

    pub(super) fn uses_receiver(&mut self, target: usize) {
        self.uses_receiver.insert(target);
    }

    pub(super) fn builtin_receiver(&mut self, value: Flow, span: Span) {
        self.builtin_receivers.push((value, self.module, span));
    }

    pub(super) fn require_receiver(&mut self, target: usize) {
        self.requires_receiver.insert(target);
    }

    pub(super) fn detached_call(&mut self, callee: Flow, span: Span) {
        self.detached.push((callee, self.module, span));
    }

    pub(super) fn seed_builtin_exception(&mut self, owner: usize, handler: Option<String>) {
        self.seed(Flow::Exception(owner, handler), Fact::Error);
    }

    fn wire_call(&mut self, target: usize, call: &CallFlow) {
        for arg in &call.args {
            self.connect(arg.clone(), Flow::AllArguments(target));
        }
        for index in 0..self.arities[target] {
            let param = Flow::Argument(target, index);
            if let Some(arg) = call.args.get(index) {
                self.connect(arg.clone(), param);
            } else {
                self.seed(param, Fact::Primitive); // omitted argument is undefined
            }
        }
        self.connect(Flow::Result(target), call.result.clone());
        self.connect(Flow::Exception(target, None), call.exception.clone());
    }

    pub(super) fn validate(mut self) -> std::result::Result<(), (usize, CompileError)> {
        // New indirect targets add edges as their function objects reach a call.
        // Each (value, fact) is processed once; all existing facts cross new edges.
        while let Some((value, fact)) = self.pending.pop() {
            if !self.facts.entry(value.clone()).or_default().insert(fact) {
                continue;
            }
            if let Some(edges) = self.edges.get(&value) {
                self.pending
                    .extend(edges.iter().map(|to| (to.clone(), fact)));
            }
            if !matches!(fact, Fact::Primitive | Fact::NestedError)
                && let Some(exceptions) = self.coercions.get(&value)
            {
                self.pending
                    .extend(exceptions.iter().map(|e| (e.clone(), Fact::Error)));
            }
            if let Fact::Object(id) = fact
                && let Some(writes) = self.property_writes.get(&value).cloned()
            {
                for write in writes {
                    self.connect(write, Flow::Contents(id));
                }
            }
            if let Fact::Object(id) = fact
                && let Some(targets) = self.property_copies.get(&value)
            {
                for target in targets.clone() {
                    self.property_writes
                        .entry(target.clone())
                        .or_default()
                        .push(Flow::Contents(id));
                    let target_facts = self.facts.get(&target).cloned().unwrap_or_default();
                    for target_fact in target_facts {
                        if let Fact::Object(target_id) = target_fact {
                            self.connect(Flow::Contents(id), Flow::Contents(target_id));
                        }
                    }
                }
            }
            if let Fact::Object(id) = fact
                && let Some(params) = self.argument_maps.get(&value).cloned()
            {
                for param in params {
                    self.connect(Flow::Contents(id), param);
                }
            }
            if let Flow::Contents(id) = value
                && matches!(fact, Fact::Error | Fact::NestedError)
            {
                // An Error reachable from an inspected object needs stack
                // formatting too. Walk aliases of this allocation.
                for (alias, facts) in &self.facts {
                    if facts.contains(&Fact::Object(id)) {
                        self.pending.push((alias.clone(), Fact::NestedError));
                    }
                }
            }
            if let Fact::Object(id) = fact
                && self.facts.get(&Flow::Contents(id)).is_some_and(|contents| {
                    contents.contains(&Fact::Error) || contents.contains(&Fact::NestedError)
                })
            {
                self.pending.push((value.clone(), Fact::NestedError));
            }
            if fact == Fact::ArrayConstructor
                && let Some(prototypes) = self.array_prototypes.get(&value).cloned()
            {
                for prototype in prototypes {
                    self.seed(prototype, Fact::Array);
                }
            }
            if let Some(calls) = self.calls.get(&value).cloned() {
                for call in calls {
                    match fact {
                        Fact::Function(target) => self.wire_call(target, &call),
                        Fact::Intrinsic(intrinsic) => {
                            self.connect(Flow::ClassInspection, call.exception.clone());
                            let (module, span) = call.site;
                            let inspected = intrinsic.inspected(call.args.len());
                            for index in inspected.clone() {
                                self.prints.push((call.args[index].clone(), module, span));
                                if index > inspected.start {
                                    self.object_formats.push((
                                        call.args[index].clone(),
                                        module,
                                        span,
                                    ));
                                }
                            }
                            self.seed(call.result, Fact::Primitive);
                        }
                        Fact::ArrayConstructor => {
                            self.seed(call.result, Fact::Array);
                            self.seed(call.exception, Fact::Error);
                        }
                        Fact::ErrorConstructor => {
                            self.seed(call.result, Fact::Error);
                            self.seed(call.exception, Fact::Error);
                        }
                        Fact::NestedError => {}
                        _ => self.seed(call.exception, Fact::Error),
                    }
                }
            }
        }
        for (callee, module, span) in self.builtin_receivers {
            if self.facts.get(&callee).is_some_and(|facts| {
                facts.iter().any(|fact| {
                matches!(fact, Fact::Function(target) if self.uses_receiver.contains(target))
            })
            }) {
                return flow_error(
                    module,
                    span,
                    "a replacement console method observing the built-in object receiver",
                );
            }
        }
        if !self.requires_receiver.is_empty() {
            for (callee, module, span) in self.detached {
                let may_require_receiver = self.facts.get(&callee).is_none_or(|facts| {
                    facts.iter().any(|fact| {
                        matches!(fact, Fact::Function(target) if self.requires_receiver.contains(target))
                    })
                });
                if may_require_receiver {
                    return flow_error(
                        module,
                        span,
                        "sloppy call with possible implicit globalThis receiver",
                    );
                }
            }
        }
        for (receiver, value, name, module, span) in self.array_iterators {
            let is_array = self
                .facts
                .get(&receiver)
                .is_some_and(|facts| facts.contains(&Fact::Array));
            let has_replacement = self
                .facts
                .get(&value)
                .is_some_and(|facts| !facts.is_empty());
            if is_array && !has_replacement {
                return flow_error(
                    module,
                    span,
                    &format!(
                        "Array.prototype.{} (array iterator protocol)",
                        String::from_utf8_lossy(&name)
                    ),
                );
            }
        }
        for (receiver, module, span) in self.stack_reads {
            if self
                .facts
                .get(&receiver)
                .is_some_and(|facts| facts.contains(&Fact::Error))
            {
                return flow_error(module, span, "reading Error.stack");
            }
        }
        for (value, module, span) in self.object_formats {
            if self.facts.get(&value).is_some_and(|facts| {
                facts
                    .iter()
                    .any(|fact| matches!(fact, Fact::Object(_) | Fact::Array))
            }) {
                return flow_error(
                    module,
                    span,
                    "numeric or JSON console format substitution for an object",
                );
            }
        }
        for (value, module, span) in self.hidden_formats {
            if self
                .facts
                .get(&value)
                .is_some_and(|facts| facts.contains(&Fact::ArgumentsObject))
            {
                return flow_error(
                    module,
                    span,
                    "console formatting of hidden arguments properties",
                );
            }
        }
        for (value, module, span) in self.prints {
            if self.facts.get(&value).is_some_and(|facts| {
                facts.contains(&Fact::Error) || facts.contains(&Fact::NestedError)
            }) {
                return flow_error(
                    module,
                    span,
                    "printing a possible built-in Error object (Node.js stack formatting)",
                );
            }
        }
        Ok(())
    }
}

fn flow_error(
    module: usize,
    span: Span,
    construct: &str,
) -> std::result::Result<(), (usize, CompileError)> {
    unsupported(span, construct).map_err(|e| (module, e))
}

impl FnGen<'_, '_, '_> {
    pub(super) fn value_flow(&self, value: &str) -> Flow {
        Flow::Value(self.body_id, value.into())
    }

    fn exception_flow(&self) -> Flow {
        Flow::Exception(self.body_id, self.handlers.last().cloned())
    }

    pub(super) fn check_call(
        &mut self,
        result: &str,
        direct: Option<usize>,
        callee: &str,
        args: &[String],
        span: Span,
    ) {
        let call = CallFlow {
            args: args.iter().map(|arg| self.value_flow(arg)).collect(),
            result: self.value_flow(result),
            exception: self.exception_flow(),
            site: (self.module_id(), span),
        };
        if let Some(target) = direct {
            self.flow.wire_call(target, &call);
        } else {
            self.flow
                .calls
                .entry(self.value_flow(callee))
                .or_default()
                .push(call);
        }
        self.branch_if_exception(result);
    }

    fn exception_dest(&mut self) -> String {
        if let Some(handler) = self.handlers.last() {
            return handler.clone();
        }
        if self.exception_exit.is_none() {
            self.exception_exit = Some(self.block());
        }
        self.exception_exit.clone().expect("exception exit")
    }

    pub(super) fn check_module_exception(&mut self, result: &str, target: usize) {
        self.flow
            .connect(Flow::ModuleException(target), self.exception_flow());
        self.branch_if_exception(result);
    }

    pub(super) fn check_console_exception(&mut self, result: &str) {
        self.flow
            .connect(Flow::ClassInspection, self.exception_flow());
        self.branch_if_exception(result);
    }

    pub(super) fn check_builtin_exception(&mut self, result: &str) {
        self.flow.seed(self.exception_flow(), Fact::Error);
        self.branch_if_exception(result);
    }

    pub(super) fn check_coercion_exception(&mut self, result: &str, operands: &[&str]) {
        let exception = self.exception_flow();
        for operand in operands {
            self.flow
                .coercions
                .entry(self.value_flow(operand))
                .or_default()
                .push(exception.clone());
        }
        self.branch_if_exception(result);
    }

    fn branch_if_exception(&mut self, result: &str) {
        let dest = self.exception_dest();
        let ok = self.block();
        let failed = self.op(format!("dyn.is_exception {result}"));
        self.term(format!("cf.cond_br {failed}, {dest}, {ok}"));
        self.start(&ok);
    }

    pub(super) fn throw_error(&mut self, kind: &str, msg: &str) {
        let dest = self.exception_dest();
        self.flow.seed(self.exception_flow(), Fact::Error);
        self.line(format!(
            "dyn.throw_error {kind}, {}",
            mlir_str(msg.as_bytes())
        ));
        self.jump(&dest);
    }

    fn take_exception(&mut self, landing: &str) -> String {
        self.start(landing);
        let value = self.op("dyn.take_exception".into());
        self.flow.connect(
            Flow::Exception(self.body_id, Some(landing.into())),
            self.value_flow(&value),
        );
        value
    }

    pub(super) fn emit_exception_exit(&mut self) {
        let Some(exit) = self.exception_exit.take() else {
            return;
        };
        self.start(&exit);
        if self.idx == 0 && self.m.linked.is_none() {
            self.term("dyn.report_exception".into());
        } else {
            let token = self.op("dyn.exception_token".into());
            self.term(format!("return {token} : !dyn.value"));
        }
    }

    pub(super) fn complete(&mut self, completion: Completion, value: Option<&str>) {
        let flow = value.map(|v| self.value_flow(v));
        self.complete_with_flow(completion, value.zip(flow));
    }

    fn complete_with_flow(&mut self, completion: Completion, payload: Option<(&str, Flow)>) {
        let depth = match &completion {
            Completion::Jump { depth, .. } => *depth,
            Completion::Return => 0,
            // Exception handlers decide which finally, if any, to enter.
            Completion::Throw => self.finalizers.len(),
        };
        if self.finalizers.len() > depth {
            self.save_completion(completion, payload);
            return;
        }

        match completion {
            Completion::Jump { dest, .. } => self.jump(&dest),
            Completion::Return => {
                let (value, flow) = payload.expect("return value");
                self.flow.connect(flow, Flow::Result(self.body_id));
                if self.m.fns[self.idx].class.derived {
                    // Constructor return validation occurs outside the constructor's
                    // own handlers, after its pending finally regions have run.
                    let receiver = self.op("dyn.load %lexthis".into());
                    let result = self.op(format!("dyn.constructor.return {receiver}, {value}"));
                    self.term(format!("return {result} : !dyn.value"));
                } else {
                    self.term(format!("return {value} : !dyn.value"));
                }
            }
            Completion::Throw => {
                let (value, flow) = payload.expect("thrown value");
                let dest = self.exception_dest();
                self.flow.connect(flow, self.exception_flow());
                self.line(format!("dyn.raise {value}"));
                self.jump(&dest);
            }
        }
    }

    // Finally regions share one body and distinguish the completions by tag.
    fn save_completion(&mut self, completion: Completion, payload: Option<(&str, Flow)>) {
        let finally = self.finalizers.last_mut().expect("active finally");
        let tag = finally
            .resumes
            .iter()
            .position(|c| *c == completion)
            .unwrap_or_else(|| {
                finally.resumes.push(completion);
                finally.resumes.len() - 1
            });
        let entry = finally.entry.clone();
        let value = match payload {
            Some((value, flow)) => {
                self.flow
                    .connect(flow, Flow::Saved(self.body_id, entry.clone(), tag));
                value.to_owned()
            }
            None => self.undefined(),
        };
        let tag = self.op(format!("arith.constant {tag} : i32"));
        self.term(format!("cf.br {entry}({tag}, {value} : i32, !dyn.value)"));
    }

    pub(super) fn try_stmt(&mut self, stmt: &TryStatement<'_>) -> Result<()> {
        let exit = self.block();
        let next = Completion::Jump {
            dest: exit.clone(),
            depth: self.finalizers.len(),
        };
        let unwind = stmt.finalizer.as_ref().map(|_| {
            let entry = self.block();
            let unwind = self.block();
            self.finalizers.push(Finally {
                entry,
                resumes: Vec::new(),
            });
            self.handlers.push(unwind.clone());
            unwind
        });
        let catch = stmt.handler.as_ref().map(|_| {
            let catch = self.block();
            self.handlers.push(catch.clone());
            catch
        });

        self.stmts(&stmt.block.body)?;
        if !self.terminated {
            self.complete(next.clone(), None);
        }

        if let Some((handler, catch)) = stmt.handler.as_ref().zip(catch) {
            self.handlers.pop();
            let value = self.take_exception(&catch);
            if let Some(param) = &handler.param {
                self.reset_pattern(&param.pattern);
                self.bind_pattern(
                    &param.pattern,
                    &value,
                    "destructuring catch bindings",
                    PatternOrigin::Catch,
                )?;
            }
            self.stmts(&handler.body.body)?;
            if !self.terminated {
                self.complete(next, None);
            }
        }

        if let Some((body, unwind)) = stmt.finalizer.as_ref().zip(unwind) {
            self.handlers.pop();
            let value = self.take_exception(&unwind);
            self.save_completion(Completion::Throw, Some((&value, self.value_flow(&value))));

            let finally = self.finalizers.pop().expect("active finally");
            self.emit_finally(body, finally)?;
        }

        self.start(&exit);
        Ok(())
    }

    fn emit_finally(&mut self, body: &BlockStatement<'_>, finally: Finally) -> Result<()> {
        let tag = self.val();
        let value = self.val();
        let entry = finally.entry;
        let _ = writeln!(self.body, "  {entry}({tag}: i32, {value}: !dyn.value):");
        self.terminated = false;
        self.stmts(&body.body)?;
        if self.terminated {
            return Ok(());
        }

        let count = finally.resumes.len();
        for (index, completion) in finally.resumes.into_iter().enumerate() {
            let other = if index + 1 < count {
                let resume = self.block();
                let other = self.block();
                let expected = self.op(format!("arith.constant {index} : i32"));
                let matches = self.op(format!("arith.cmpi eq, {tag}, {expected} : i32"));
                self.term(format!("cf.cond_br {matches}, {resume}, {other}"));
                self.start(&resume);
                Some(other)
            } else {
                None
            };
            let flow = Flow::Saved(self.body_id, entry.clone(), index);
            let payload =
                (!matches!(completion, Completion::Jump { .. })).then_some((&*value, flow));
            self.complete_with_flow(completion, payload);
            if let Some(other) = other {
                self.start(&other);
            }
        }
        Ok(())
    }
}
