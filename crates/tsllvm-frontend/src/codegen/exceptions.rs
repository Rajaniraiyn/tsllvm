//! Exception edges and the completion saved while a finally block runs.

use std::collections::{BTreeMap, HashMap, HashSet};

use super::*;
use crate::intrinsic_registry::Intrinsic;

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
    PrivateProperty(usize, SymbolId, Vec<u8>),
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
    BigIntConstructor,
    BigIntPrototype,
    BigIntFactory,
    BigInt,
    BoxedBigInt,
    RealmGlobal,
    TextDecoderConstructor,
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
    spread: bool,
    exception: Flow,
    site: (usize, Span),
    formats: Vec<(usize, Vec<u8>)>,
}

pub(super) struct ErrorFlow {
    pub(super) regexps: regexp::Regexps,
    pub(super) dynamic_functions: String,
    pub(super) test262_scripts: std::collections::BTreeMap<String, String>,
    pub(super) dynamic_site: Option<Span>,
    pub(super) namespaces: std::collections::BTreeSet<graph::namespaces::Namespace>,
    discarded_spans: HashMap<usize, BTreeMap<u32, u32>>,
    discarded_functions: HashSet<usize>,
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
    array_prototypes: HashMap<Flow, Vec<Flow>>,
    pub(super) bigint_edges: HashMap<Flow, Vec<(Flow, Fact)>>,
    builtin_members: HashMap<Flow, Vec<(Vec<u8>, Flow)>>,
    text_decoder_labels: Vec<(Flow, usize, Span)>,
    hidden_formats: Vec<(Flow, usize, Span)>,
    next_object: usize,
}

impl ErrorFlow {
    pub(super) fn new(arities: Vec<usize>) -> Self {
        Self {
            regexps: regexp::Regexps::default(),
            dynamic_functions: String::new(),
            test262_scripts: Default::default(),
            dynamic_site: None,
            namespaces: Default::default(),
            discarded_spans: HashMap::new(),
            discarded_functions: HashSet::new(),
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
            array_prototypes: HashMap::new(),
            bigint_edges: HashMap::new(),
            builtin_members: HashMap::new(),
            text_decoder_labels: Vec::new(),
            hidden_formats: Vec::new(),
            next_object: 0,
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

    pub(super) fn discard_span(&mut self, owner: usize, span: Span) {
        let spans = self.discarded_spans.entry(owner).or_default();
        spans.insert(span.start, span.end);
    }

    pub(super) fn discard_function(&mut self, id: usize, parent: usize, info: &FnInfo<'_>) -> bool {
        let span = info.node.span();
        // A function declaration can be instantiated even if its statement
        // comes after an abrupt completion. Its nested bodies remain live.
        let declaration = matches!(info.node, FunctionNode::Ordinary(f) if f.is_declaration());
        let discarded = self.discarded_functions.contains(&parent)
            || !declaration
                && self.discarded_spans.get(&parent).is_some_and(|spans| {
                    spans
                        .range(..=span.start)
                        .next_back()
                        .is_some_and(|(_, end)| *end >= span.end)
                });
        if discarded {
            self.discarded_functions.insert(id);
        }
        discarded
    }

    pub(super) fn print(&mut self, value: Flow, span: Span) {
        self.prints
            .push((value, self.module, self.dynamic_site.unwrap_or(span)));
    }

    pub(super) fn hidden_format(&mut self, value: Flow, span: Span) {
        self.hidden_formats
            .push((value, self.module, self.dynamic_site.unwrap_or(span)));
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

    pub(super) fn write_private_property(&mut self, property: Flow, receiver: Flow, value: Flow) {
        self.connect(value.clone(), property);
        self.property_writes
            .entry(receiver)
            .or_default()
            .push(value);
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

    pub(super) fn read_property(&mut self, name: Option<&[u8]>, receiver: Flow, value: Flow) {
        if let Some(name) = name {
            if matches!(
                name,
                b"prototype"
                    | b"constructor"
                    | b"asIntN"
                    | b"asUintN"
                    | b"valueOf"
                    | b"BigInt"
                    | b"TextDecoder"
            ) {
                self.builtin_members
                    .entry(receiver.clone())
                    .or_default()
                    .push((name.into(), value.clone()));
            }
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
        } else {
            self.connect(Flow::AnyProperty, value);
        }
    }

    pub(super) fn seed_builtin_exception(&mut self, owner: usize, handler: Option<String>) {
        self.seed(Flow::Exception(owner, handler), Fact::Error);
    }

    pub(super) fn text_decoder_label(&mut self, callee: Flow, span: Span) {
        self.text_decoder_labels
            .push((callee, self.module, self.dynamic_site.unwrap_or(span)));
    }

    fn wire_call(&mut self, target: usize, call: &CallFlow) {
        for arg in &call.args {
            self.connect(arg.clone(), Flow::AllArguments(target));
        }
        if call.spread {
            self.connect(Flow::ArrayElement, Flow::AllArguments(target));
        }
        for index in 0..self.arities[target] {
            let param = Flow::Argument(target, index);
            if call.spread {
                self.connect(Flow::ArrayElement, param.clone());
                self.seed(param, Fact::Primitive);
            } else if let Some(arg) = call.args.get(index) {
                self.connect(arg.clone(), param);
            } else {
                self.seed(param, Fact::Primitive); // omitted argument is undefined
            }
        }
        self.connect(Flow::Result(target), call.result.clone());
        self.connect(Flow::Exception(target, None), call.exception.clone());
    }

    fn needs_validation(&self) -> bool {
        !self.prints.is_empty()
            || !self.hidden_formats.is_empty()
            || self.pending.iter().any(|(_, fact)| {
                matches!(fact, Fact::Intrinsic(_))
                    || !self.text_decoder_labels.is_empty()
                        && matches!(fact, Fact::TextDecoderConstructor | Fact::RealmGlobal)
            })
    }

    pub(super) fn validate(mut self) -> std::result::Result<(), (usize, CompileError)> {
        let profile = std::env::var_os("TSLLVM_PROFILE_FRONTEND").is_some();
        let report = |flow: &Self, reached_facts: usize, complete: bool| {
            let edges: usize = flow.edges.values().map(Vec::len).sum();
            eprintln!(
                r#"tsllvm-error-flow: {{"complete":{complete},"reached_facts":{reached_facts},"edges":{edges}}}"#
            );
        };
        let mut reached_facts = 0usize;
        if profile {
            report(&self, reached_facts, false);
        }
        if !self.needs_validation() {
            if profile {
                report(&self, reached_facts, true);
            }
            return Ok(());
        }
        // New indirect targets add edges as their function objects reach a call.
        // Each (value, fact) is processed once; all existing facts cross new edges.
        let mut object_aliases = HashMap::<usize, Vec<Flow>>::new();
        while let Some((value, fact)) = self.pending.pop() {
            if !self.facts.entry(value.clone()).or_default().insert(fact) {
                continue;
            }
            if profile {
                reached_facts += 1;
                if reached_facts.is_multiple_of(262_144) {
                    report(&self, reached_facts, false);
                }
            }
            if let Some(edges) = self.edges.get(&value) {
                self.pending
                    .extend(edges.iter().map(|to| (to.clone(), fact)));
            }
            if let Fact::Object(id) = fact {
                object_aliases.entry(id).or_default().push(value.clone());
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
                if let Some(aliases) = object_aliases.get(&id) {
                    self.pending.extend(
                        aliases
                            .iter()
                            .map(|alias| (alias.clone(), Fact::NestedError)),
                    );
                }
            }
            if let Fact::Object(id) = fact
                && self.facts.get(&Flow::Contents(id)).is_some_and(|contents| {
                    contents.contains(&Fact::Error) || contents.contains(&Fact::NestedError)
                })
            {
                self.pending.push((value.clone(), Fact::NestedError));
            }
            if fact == Fact::BigInt
                && let Some(outputs) = self.bigint_edges.get(&value)
            {
                self.pending.extend(outputs.iter().cloned());
            }
            if let Some(members) = self.builtin_members.get(&value).cloned() {
                for (name, result) in members {
                    let output = match (fact, name.as_slice()) {
                        (Fact::BigIntConstructor, b"prototype") => Fact::BigIntPrototype,
                        (Fact::RealmGlobal, b"BigInt") => Fact::BigIntConstructor,
                        (Fact::RealmGlobal, b"TextDecoder") => Fact::TextDecoderConstructor,
                        (
                            Fact::BigInt | Fact::BoxedBigInt | Fact::BigIntPrototype,
                            b"constructor",
                        ) => Fact::BigIntConstructor,
                        (Fact::BigIntConstructor, b"asIntN" | b"asUintN")
                        | (Fact::BigInt | Fact::BoxedBigInt | Fact::BigIntPrototype, b"valueOf") => {
                            Fact::BigIntFactory
                        }
                        _ => continue,
                    };
                    self.seed(result, output);
                }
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
                            if call.spread {
                                self.prints.push((Flow::ArrayElement, module, span));
                                self.hidden_formats.push((Flow::ArrayElement, module, span));
                            }
                            let inspected = intrinsic.inspected(call.args.len());
                            for argument in &call.args[inspected.clone()] {
                                self.prints.push((argument.clone(), module, span));
                            }
                            for index in super::console_format::hidden_argument_indices(
                                call.formats.iter().find_map(|(index, format)| {
                                    (*index == inspected.start).then_some(format.as_slice())
                                }),
                                inspected.len(),
                            ) {
                                self.hidden_formats.push((
                                    call.args[inspected.start + index].clone(),
                                    module,
                                    span,
                                ));
                            }
                            self.seed(call.result, Fact::Primitive);
                        }
                        Fact::ArrayConstructor => {
                            self.seed(call.result, Fact::Array);
                            self.seed(call.exception, Fact::Error);
                        }
                        Fact::BigIntConstructor | Fact::BigIntFactory => {
                            self.seed(call.result, Fact::BigInt);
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
        if profile {
            report(&self, reached_facts, true);
        }
        for (callee, module, span) in self.text_decoder_labels {
            if self
                .facts
                .get(&callee)
                .is_some_and(|facts| facts.contains(&Fact::TextDecoderConstructor))
            {
                return flow_error(
                    module,
                    span,
                    "TextDecoder labels other than a known UTF-8 label",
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
        args: Option<&[String]>,
        span: Span,
    ) {
        let formats = args
            .unwrap_or_default()
            .iter()
            .enumerate()
            .filter_map(|(index, arg)| self.constant_strings.get(arg).cloned().map(|s| (index, s)))
            .collect();
        let call = CallFlow {
            formats,
            args: args
                .unwrap_or_default()
                .iter()
                .map(|arg| self.value_flow(arg))
                .collect(),
            result: self.value_flow(result),
            spread: args.is_none(),
            exception: self.exception_flow(),
            site: (self.module_id(), self.flow.dynamic_site.unwrap_or(span)),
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

    pub(super) fn check_tdz_exception(&mut self, result: &str, may_throw: bool) {
        if may_throw {
            self.flow.seed(self.exception_flow(), Fact::Error);
        }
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
        let failed = self.op(format!(
            "{dyn_op_is_exception} {result}",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        ));
        // This fresh normal successor has no other predecessor.
        let reaching_stores = std::mem::take(&mut self.reaching_stores);
        self.term(format!("cf.cond_br {failed}, {dest}, {ok}"));
        self.start(&ok);
        self.reaching_stores = reaching_stores;
    }

    pub(super) fn throw_error(&mut self, kind: &str, msg: &str) {
        self.throw_error_wtf8(kind, msg.as_bytes());
    }

    pub(super) fn throw_error_wtf8(&mut self, kind: &str, msg: &[u8]) {
        let dest = self.exception_dest();
        self.flow.seed(self.exception_flow(), Fact::Error);
        self.line(format!(
            "{dyn_op_throw_error} {kind}, {}",
            mlir_str(msg),
            dyn_op_throw_error = crate::dyn_ops::DynOp::ThrowError
        ));
        self.jump(&dest);
    }

    pub(super) fn take_exception(&mut self, landing: &str) -> String {
        self.start(landing);
        self.take_pending_exception(landing)
    }

    fn take_pending_exception(&mut self, landing: &str) -> String {
        let value = self.op(dyn_op_name!(TakeException).into());
        self.flow.connect(
            Flow::Exception(self.body_id, Some(landing.into())),
            self.value_flow(&value),
        );
        value
    }

    pub(super) fn propagate_throw(&mut self, flow: Flow, raise: impl FnOnce(&mut Self)) {
        let dest = self.exception_dest();
        self.flow.connect(flow, self.exception_flow());
        raise(self);
        self.jump(&dest);
    }

    pub(super) fn emit_exception_exit(&mut self) {
        let Some(exit) = self.exception_exit.take() else {
            return;
        };
        self.start(&exit);
        if self.idx == 0 && self.m.linked.is_none() && self.m.eval_entry.is_none() {
            self.term(dyn_op_name!(ReportException).into());
        } else {
            self.term(dyn_op_name!(ReturnException).into());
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
            self.save_completion(completion, payload, None);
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
                    let receiver = self.op(concat!(dyn_op_name!(Load), " %lexthis").into());
                    let result = self.op(format!(
                        "{dyn_op_constructor_return} {receiver}, {value}",
                        dyn_op_constructor_return = crate::dyn_ops::DynOp::ConstructorReturn
                    ));
                    self.term(format!("return {result} : !dyn.value"));
                } else {
                    self.term(format!("return {value} : !dyn.value"));
                }
            }
            Completion::Throw => {
                let (value, flow) = payload.expect("thrown value");
                self.propagate_throw(flow, |g| {
                    g.line(format!(
                        "{dyn_op_raise} {value}",
                        dyn_op_raise = crate::dyn_ops::DynOp::Raise
                    ))
                });
            }
        }
    }

    // Finally regions share one body and distinguish the completions by tag.
    fn save_completion(
        &mut self,
        completion: Completion,
        payload: Option<(&str, Flow)>,
        throw_site: Option<&str>,
    ) {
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
        if self.m.throw_display_path.is_some() {
            let source = throw_site
                .map(str::to_owned)
                .unwrap_or_else(|| self.op("arith.constant 0 : i64".into()));
            self.term(format!(
                "cf.br {entry}({tag}, {value}, {source} : i32, !dyn.value, i64)"
            ));
        } else {
            self.term(format!("cf.br {entry}({tag}, {value} : i32, !dyn.value)"));
        }
    }

    fn save_pending_throw(&mut self, landing: &str) {
        self.start(landing);
        let source = self
            .m
            .throw_display_path
            .is_some()
            .then(|| self.op(dyn_op_name!(ExceptionSite).into()));
        let value = self.take_pending_exception(landing);
        self.save_completion(
            Completion::Throw,
            Some((&value, self.value_flow(&value))),
            source.as_deref(),
        );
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

        self.reset_eval_result();
        self.stmts(&stmt.block.body)?;
        if !self.terminated {
            self.complete(next.clone(), None);
        }

        if let Some((handler, catch)) = stmt.handler.as_ref().zip(catch) {
            self.handlers.pop();
            let value = self.take_exception(&catch);
            self.reset_eval_result();
            if let Some(param) = &handler.param {
                self.reset_pattern(&param.pattern);
                self.bind_pattern(&param.pattern, &value, PatternOrigin::Catch)?;
            }
            self.stmts(&handler.body.body)?;
            if !self.terminated {
                self.complete(next, None);
            }
        }

        if let Some((body, unwind)) = stmt.finalizer.as_ref().zip(unwind) {
            self.handlers.pop();
            self.save_pending_throw(&unwind);

            let finally = self.finalizers.pop().expect("active finally");
            self.emit_finally(body, finally)?;
        }

        self.start(&exit);
        Ok(())
    }

    pub(super) fn begin_cleanup(&mut self) -> String {
        let entry = self.block();
        let unwind = self.block();
        self.finalizers.push(Finally {
            entry,
            resumes: Vec::new(),
        });
        self.handlers.push(unwind.clone());
        unwind
    }

    pub(super) fn end_iterator_cleanup(
        &mut self,
        unwind: &str,
        record: &str,
        async_site: Option<Span>,
    ) {
        self.handlers.pop();
        self.save_pending_throw(unwind);
        let finally = self.finalizers.pop().expect("active iterator cleanup");
        let (tag, value, source) = self.start_finally(&finally.entry);
        self.resume_completions(
            finally,
            &tag,
            &value,
            source.as_deref(),
            |g, completion, _| {
                if async_site.is_some() {
                    g.close_async_iterator(record, *completion == Completion::Throw, async_site);
                } else if *completion == Completion::Throw {
                    g.op(format!(
                        "{dyn_op_iterator_close_abrupt} {record}",
                        dyn_op_iterator_close_abrupt = crate::dyn_ops::DynOp::IteratorCloseAbrupt
                    ));
                } else {
                    g.checked_object_op(format!(
                        "{dyn_op_iterator_close} {record}",
                        dyn_op_iterator_close = crate::dyn_ops::DynOp::IteratorClose
                    ));
                }
            },
        );
    }

    pub(super) fn end_disposal_cleanup(
        &mut self,
        unwind: &str,
        stack: &str,
        persistent: bool,
        asynchronous: bool,
    ) {
        self.handlers.pop();
        self.save_pending_throw(unwind);
        let finally = self.finalizers.pop().expect("active disposal cleanup");
        let (tag, value, source) = self.start_finally(&finally.entry);
        self.resume_completions(
            finally,
            &tag,
            &value,
            source.as_deref(),
            |g, completion, value| {
                let has_pending = *completion == Completion::Throw;
                let pending = if has_pending {
                    value.to_owned()
                } else {
                    g.undefined()
                };
                if asynchronous {
                    g.dispose_async_scope(stack, &pending, has_pending);
                } else {
                    g.checked_object_op(format!(
                        "{dyn_op_disposal_close} {stack}, {pending}, {has_pending}, {persistent}",
                        dyn_op_disposal_close = crate::dyn_ops::DynOp::DisposalClose
                    ));
                }
            },
        );
    }

    fn emit_finally(&mut self, body: &BlockStatement<'_>, finally: Finally) -> Result<()> {
        let (tag, value, source) = self.start_finally(&finally.entry);
        let previous = self.load_eval_result();
        self.reset_eval_result();
        self.stmts(&body.body)?;
        if !self.terminated {
            if let Some(previous) = previous {
                self.save_eval_result(&previous);
            }
            self.resume_completions(finally, &tag, &value, source.as_deref(), |_, _, _| {});
        }
        Ok(())
    }

    fn start_finally(&mut self, entry: &str) -> (String, String, Option<String>) {
        let tag = self.val();
        let value = self.val();
        let source = self.m.throw_display_path.is_some().then(|| self.val());
        let source_arg = source
            .as_ref()
            .map_or_else(String::new, |source| format!(", {source}: i64"));
        let _ = writeln!(
            self.body,
            "  {entry}({tag}: i32, {value}: !dyn.value{source_arg}):"
        );
        self.terminated = false;
        (tag, value, source)
    }

    fn resume_completions(
        &mut self,
        finally: Finally,
        tag: &str,
        value: &str,
        source: Option<&str>,
        mut cleanup: impl FnMut(&mut Self, &Completion, &str),
    ) {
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
            cleanup(self, &completion, value);
            let flow = Flow::Saved(self.body_id, finally.entry.clone(), index);
            if let Some(source) = source.filter(|_| completion == Completion::Throw) {
                self.propagate_throw(flow, |g| {
                    g.line(format!(
                        "{dyn_op_resume_raise} {value}, {source}",
                        dyn_op_resume_raise = crate::dyn_ops::DynOp::ResumeRaise
                    ))
                });
            } else {
                let payload =
                    (!matches!(completion, Completion::Jump { .. })).then_some((value, flow));
                self.complete_with_flow(completion, payload);
            }
            if let Some(other) = other {
                self.start(&other);
            }
        }
    }
}
