//! Immutable analyses over verified [`ts_hir`] programs.

use std::{collections::BTreeMap, error::Error, fmt};

use ts_hir::{BindingId, BindingReference, ExpressionKind, FunctionId, Program, ReferenceAccess};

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
}
