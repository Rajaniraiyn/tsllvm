//! Immutable analyses over verified [`ts_hir`] programs.

use std::{collections::BTreeMap, error::Error, fmt};

use ts_hir::{
    BindingId, BindingReference, ExpressionId, ExpressionKind, FunctionId, Program,
    ReferenceAccess, ScopeId,
};

/// Closure-capture facts indexed by function and binding IDs.
#[derive(Debug)]
pub struct CaptureFacts {
    functions: Vec<FunctionCaptures>,
    captured_bindings: Vec<bool>,
}

impl CaptureFacts {
    #[must_use]
    pub fn function(&self, function: FunctionId) -> &FunctionCaptures {
        &self.functions[function.index()]
    }

    #[must_use]
    pub fn is_captured(&self, binding: BindingId) -> bool {
        self.captured_bindings[binding.index()]
    }
}

/// Bindings directly referenced across one function's lexical boundary.
#[derive(Debug)]
pub struct FunctionCaptures {
    pub function: FunctionId,
    pub bindings: Vec<Capture>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Capture {
    pub binding: BindingId,
    pub access: CaptureAccess,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct CaptureAccess {
    pub read: bool,
    pub write: bool,
}

impl CaptureAccess {
    fn include(&mut self, access: ReferenceAccess) {
        match access {
            ReferenceAccess::Read => self.read = true,
            ReferenceAccess::Write => self.write = true,
            ReferenceAccess::ReadWrite => {
                self.read = true;
                self.write = true;
            }
        }
    }
}

/// Compute direct closure captures without choosing an environment layout.
///
/// A nested function records a capture when one of its references resolves to
/// a binding owned by another function or by module scope. Intermediate
/// pass-through environments are deliberately not invented here; environment
/// representation belongs to lowering.
///
/// # Errors
///
/// Returns an error when HIR verification fails or multiple functions claim
/// the same function scope.
pub fn analyze_captures(program: &Program) -> Result<CaptureFacts, AnalysisError> {
    program
        .verify()
        .map_err(|error| AnalysisError::new(format!("invalid HIR: {error}")))?;

    let owning_function = function_owners(program)?;

    let mut captures = vec![BTreeMap::<BindingId, CaptureAccess>::new(); program.functions.len()];
    let mut captured_bindings = vec![false; program.bindings.len()];
    for expression in &program.expressions {
        let ExpressionKind::Binding(reference) = &expression.kind else {
            continue;
        };
        let BindingReference::Local(binding) = reference.target else {
            continue;
        };
        let Some(consumer) = owning_function[reference.scope.index()] else {
            continue;
        };
        let owner = owning_function[program.bindings[binding.index()].scope.index()];
        if owner == Some(consumer) {
            continue;
        }

        captures[consumer.index()]
            .entry(binding)
            .or_default()
            .include(reference.access);
        captured_bindings[binding.index()] = true;
    }

    let functions = captures
        .into_iter()
        .enumerate()
        .map(|(index, bindings)| FunctionCaptures {
            function: FunctionId::from_index(index),
            bindings: bindings
                .into_iter()
                .map(|(binding, access)| Capture { binding, access })
                .collect(),
        })
        .collect();

    Ok(CaptureFacts {
        functions,
        captured_bindings,
    })
}

/// Conservative call-target facts indexed by call expression ID.
#[derive(Debug)]
pub struct CallFacts {
    sites: Vec<Option<CallSite>>,
    callees: Vec<Vec<FunctionId>>,
    has_dynamic_calls: Vec<bool>,
}

impl CallFacts {
    #[must_use]
    pub fn site(&self, expression: ExpressionId) -> Option<CallSite> {
        self.sites[expression.index()]
    }

    #[must_use]
    pub fn callees(&self, function: FunctionId) -> &[FunctionId] {
        &self.callees[function.index()]
    }

    #[must_use]
    pub fn has_dynamic_calls(&self, function: FunctionId) -> bool {
        self.has_dynamic_calls[function.index()]
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct CallSite {
    pub caller: Option<FunctionId>,
    pub target: CallTarget,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum CallTarget {
    Known(FunctionId),
    Dynamic,
}

/// Resolve calls that are provably bound to one function declaration.
///
/// Function bindings with writes are dynamic. A direct `eval` or `with` scope
/// on the lexical lookup path also prevents a known-target result. Function
/// expressions invoked directly remain known without a binding lookup.
///
/// # Errors
///
/// Returns an error when HIR verification fails or function scopes conflict.
pub fn analyze_calls(program: &Program) -> Result<CallFacts, AnalysisError> {
    program
        .verify()
        .map_err(|error| AnalysisError::new(format!("invalid HIR: {error}")))?;
    let owning_function = function_owners(program)?;

    let mut binding_functions = vec![None; program.bindings.len()];
    for index in 0..program.functions.len() {
        let function = FunctionId::from_index(index);
        if let Some(binding) = program.functions[index].binding {
            binding_functions[binding.index()] = Some(function);
        }
    }

    let mut written = vec![false; program.bindings.len()];
    for expression in &program.expressions {
        let ExpressionKind::Binding(reference) = &expression.kind else {
            continue;
        };
        let BindingReference::Local(binding) = reference.target else {
            continue;
        };
        if matches!(
            reference.access,
            ReferenceAccess::Write | ReferenceAccess::ReadWrite
        ) {
            written[binding.index()] = true;
        }
    }

    let mut sites = vec![None; program.expressions.len()];
    let mut callees = vec![Vec::new(); program.functions.len()];
    let mut has_dynamic_calls = vec![false; program.functions.len()];
    for (index, expression) in program.expressions.iter().enumerate() {
        let ExpressionKind::Call { callee, .. } = expression.kind else {
            continue;
        };
        let caller = owning_function[expression.scope.index()];
        let target = known_callee(
            program,
            expression.scope,
            callee,
            &binding_functions,
            &written,
        )
        .map_or(CallTarget::Dynamic, CallTarget::Known);
        sites[index] = Some(CallSite { caller, target });

        if let Some(caller) = caller {
            match target {
                CallTarget::Known(target_function) => {
                    if !callees[caller.index()].contains(&target_function) {
                        callees[caller.index()].push(target_function);
                    }
                }
                CallTarget::Dynamic => has_dynamic_calls[caller.index()] = true,
            }
        }
    }
    for targets in &mut callees {
        targets.sort_unstable();
    }

    Ok(CallFacts {
        sites,
        callees,
        has_dynamic_calls,
    })
}

fn known_callee(
    program: &Program,
    call_scope: ScopeId,
    callee: ExpressionId,
    binding_functions: &[Option<FunctionId>],
    written: &[bool],
) -> Option<FunctionId> {
    match &program.expressions[callee.index()].kind {
        ExpressionKind::Function(function) => Some(*function),
        ExpressionKind::Binding(reference) => {
            let BindingReference::Local(binding) = reference.target else {
                return None;
            };
            let function = binding_functions[binding.index()]?;
            if written[binding.index()]
                || dynamic_lookup_path(program, call_scope, program.bindings[binding.index()].scope)
            {
                None
            } else {
                Some(function)
            }
        }
        _ => None,
    }
}

fn dynamic_lookup_path(program: &Program, mut scope: ScopeId, binding_scope: ScopeId) -> bool {
    loop {
        let flags = program.scopes[scope.index()].flags;
        if flags.direct_eval || flags.with {
            return true;
        }
        if scope == binding_scope {
            return false;
        }
        let Some(parent) = program.scopes[scope.index()].parent else {
            return true;
        };
        scope = parent;
    }
}

fn function_owners(program: &Program) -> Result<Vec<Option<FunctionId>>, AnalysisError> {
    let mut declared_function = vec![None; program.scopes.len()];
    for index in 0..program.functions.len() {
        let function = FunctionId::from_index(index);
        let scope = program.functions[index].scope;
        if declared_function[scope.index()].replace(function).is_some() {
            return Err(AnalysisError::new(
                "multiple functions claim the same function scope",
            ));
        }
    }

    let mut owning_function = vec![None; program.scopes.len()];
    for (index, scope) in program.scopes.iter().enumerate() {
        owning_function[index] = declared_function[index].or_else(|| {
            scope
                .parent
                .and_then(|parent| owning_function[parent.index()])
        });
    }
    Ok(owning_function)
}

#[derive(Debug, Eq, PartialEq)]
pub struct AnalysisError {
    message: String,
}

impl AnalysisError {
    fn new(message: impl Into<String>) -> Self {
        Self {
            message: message.into(),
        }
    }
}

impl fmt::Display for AnalysisError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(&self.message)
    }
}

impl Error for AnalysisError {}

#[cfg(test)]
mod tests {
    use super::*;

    fn function_named(program: &Program, name: &str) -> FunctionId {
        let index = program
            .functions
            .iter()
            .position(|function| function.name.as_deref() == Some(name))
            .unwrap();
        FunctionId::from_index(index)
    }

    fn binding_named(program: &Program, name: &str) -> BindingId {
        let index = program
            .bindings
            .iter()
            .position(|binding| binding.name == name)
            .unwrap();
        BindingId::from_index(index)
    }

    #[test]
    fn finds_nested_reads_and_writes() {
        let hir = ts_resolver::resolve_source(
            "let moduleValue = 1; function outer(parameter) { let local = 2; function inner() { parameter += moduleValue; return local; } return inner(); }",
            "test.js",
        )
        .unwrap();
        let facts = analyze_captures(&hir).unwrap();
        let inner = facts.function(function_named(&hir, "inner"));

        let parameter = binding_named(&hir, "parameter");
        let local = binding_named(&hir, "local");
        let module_value = binding_named(&hir, "moduleValue");
        assert_eq!(inner.bindings.len(), 3);
        assert_eq!(
            inner
                .bindings
                .iter()
                .find(|capture| capture.binding == parameter),
            Some(&Capture {
                binding: parameter,
                access: CaptureAccess {
                    read: true,
                    write: true,
                },
            })
        );
        assert!(facts.is_captured(local));
        assert!(facts.is_captured(module_value));
    }

    #[test]
    fn does_not_capture_same_function_locals() {
        let hir = ts_resolver::resolve_source(
            "function add(left, right) { let sum = left + right; return sum; }",
            "test.js",
        )
        .unwrap();
        let facts = analyze_captures(&hir).unwrap();
        let add = facts.function(function_named(&hir, "add"));

        assert!(add.bindings.is_empty());
        assert!(!facts.is_captured(binding_named(&hir, "sum")));
    }

    #[test]
    fn resolves_unmodified_function_bindings() {
        let hir = ts_resolver::resolve_source(
            "function add(left, right) { return left + right; } function run() { return add(1, 2); } run();",
            "test.js",
        )
        .unwrap();
        let facts = analyze_calls(&hir).unwrap();
        let add = function_named(&hir, "add");
        let run = function_named(&hir, "run");

        assert_eq!(facts.callees(run), &[add]);
        assert!(!facts.has_dynamic_calls(run));
        assert!(facts
            .sites
            .iter()
            .flatten()
            .any(|site| { site.caller == Some(run) && site.target == CallTarget::Known(add) }));
    }

    #[test]
    fn treats_reassigned_function_bindings_as_dynamic() {
        let hir = ts_resolver::resolve_source(
            "function target() {} function replacement() {} function run() { target = replacement; target(); } run();",
            "test.js",
        )
        .unwrap();
        let facts = analyze_calls(&hir).unwrap();
        let run = function_named(&hir, "run");

        assert!(facts.callees(run).is_empty());
        assert!(facts.has_dynamic_calls(run));
        assert!(facts
            .sites
            .iter()
            .flatten()
            .any(|site| { site.caller == Some(run) && site.target == CallTarget::Dynamic }));
    }

    #[test]
    fn direct_eval_blocks_static_binding_assumptions() {
        let hir = ts_resolver::resolve_source(
            "function target() {} function run() { eval('target = other'); target(); } run();",
            "test.js",
        )
        .unwrap();
        let facts = analyze_calls(&hir).unwrap();
        let run = function_named(&hir, "run");

        assert!(facts.callees(run).is_empty());
        assert!(facts.has_dynamic_calls(run));
    }

    #[test]
    fn resolves_immediately_invoked_arrow() {
        let hir = ts_resolver::resolve_source(
            "function run() { return ((value) => value)(1); } run();",
            "test.js",
        )
        .unwrap();
        let facts = analyze_calls(&hir).unwrap();
        let run = function_named(&hir, "run");
        let arrow = hir
            .functions
            .iter()
            .position(|function| function.flags.arrow)
            .map(FunctionId::from_index)
            .unwrap();

        assert_eq!(facts.callees(run), &[arrow]);
    }
}
