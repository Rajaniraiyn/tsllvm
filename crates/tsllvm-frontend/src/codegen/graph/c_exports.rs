//! Native entry points over the same live binding slots as ES module imports.

use super::*;

pub(crate) const PREFIX: &str = "tsllvm_c_";

pub(crate) struct CExports<'a> {
    functions: Vec<Export<'a>>,
}

struct Export<'a> {
    name: &'a str,
    symbol: SymbolId,
    arity: usize,
    returns_number: bool,
}

impl<'a> CExports<'a> {
    pub(crate) fn collect(
        program: &Program<'_>,
        exports: impl Iterator<Item = (&'a str, Option<SymbolId>, Span)>,
    ) -> Result<Self> {
        let functions: HashMap<_, _> = program
            .body
            .iter()
            .filter_map(modules::hoistable)
            .filter_map(|f| Some((f.id.as_ref()?.symbol_id.get()?, f)))
            .collect();
        let mut result = Vec::new();
        for (name, symbol, span) in exports {
            let Some((symbol, function)) = symbol.and_then(|id| Some((id, *functions.get(&id)?)))
            else {
                return unsupported(
                    span,
                    &format!("C export {name:?} requires a local function declaration"),
                );
            };
            if !name.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_') || name.is_empty() {
                return unsupported(span, &format!("C export name {name:?}"));
            }
            if function.r#async
                || function.generator
                || function.body.is_none()
                || function.type_parameters.is_some()
            {
                return unsupported(
                    span,
                    &format!("C export {name:?} requires a synchronous, nongeneric function"),
                );
            }
            if function.params.rest.is_some()
                || function.params.items.iter().any(|param| {
                    param.optional
                        || !matches!(param.pattern, BindingPattern::BindingIdentifier(_))
                        || !param.type_annotation.as_ref().is_some_and(|annotation| {
                            matches!(annotation.type_annotation, TSType::TSNumberKeyword(_))
                        })
                })
            {
                return unsupported(
                    span,
                    &format!(
                        "C export {name:?} requires fixed, explicitly typed number parameters"
                    ),
                );
            }
            let returns_number = match function.return_type.as_ref().map(|r| &r.type_annotation) {
                Some(TSType::TSNumberKeyword(_)) => true,
                Some(TSType::TSVoidKeyword(_)) => false,
                _ => {
                    return unsupported(
                        span,
                        &format!("C export {name:?} requires an explicit number or void result"),
                    );
                }
            };
            result.push(Export {
                name,
                symbol,
                arity: function.params.items.len(),
                returns_number,
            });
        }
        if result.is_empty() {
            return unsupported(program.span, "library without C exports");
        }
        Ok(Self { functions: result })
    }

    pub(crate) fn emit(&self, out: &mut String, header: &mut String) {
        for name in ["tsllvm_rt_library_enter", "tsllvm_rt_library_leave"] {
            FunctionBuilder::new(name).private(true).declare(out);
        }
        header.push_str("#ifdef __cplusplus\nextern \"C\" {\n#endif\n");
        for export in &self.functions {
            export.emit(out, header);
        }
        header.push_str("#ifdef __cplusplus\n}\n#endif\n");
    }
}

impl Export<'_> {
    fn emit(&self, out: &mut String, header: &mut String) {
        let name = format!("{PREFIX}{}", self.name);
        let args = (0..self.arity)
            .map(|i| format!("%arg{i}: f64"))
            .collect::<Vec<_>>()
            .join(", ");
        let c_args = if self.arity == 0 {
            "void".into()
        } else {
            vec!["double"; self.arity].join(", ")
        };
        let (result, c_type) = if self.returns_number {
            (Some("f64"), "double")
        } else {
            (None, "void")
        };
        let _ = writeln!(header, "{c_type} {name}({c_args});");
        let slot = global_name(0, self.symbol);
        let function = FunctionBuilder::new(&name).arguments(&args).returns(result);
        function.begin(out);
        out.push_str("    func.call @tsllvm_rt_library_enter() : () -> ()\n");
        let _ = writeln!(
            out,
            "    %slot = {dyn_op_global_ref} @{slot}\n    %callee = {dyn_op_load} %slot",
            dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
            dyn_op_load = crate::dyn_ops::DynOp::Load
        );
        out.push_str(concat!("    %this = ", dyn_op_name!(Undefined), "\n"));
        for i in 0..self.arity {
            let _ = writeln!(
                out,
                "    %value{i} = {dyn_op_box_scalar} %arg{i} : f64",
                dyn_op_box_scalar = crate::dyn_ops::DynOp::BoxScalar
            );
        }
        let values = (0..self.arity)
            .map(|i| format!("%value{i}"))
            .collect::<Vec<_>>()
            .join(", ");
        let _ = writeln!(
            out,
            "    %result = {dyn_op_invoke} %callee, %this({values}) \"{name}\"",
            dyn_op_invoke = crate::dyn_ops::DynOp::Invoke
        );
        out.push_str(concat!(
            "    %threw = ",
            dyn_op_name!(IsException),
            " %result\n\x20   cf.cond_br %threw, ^error, ^returned\n\x20 ^returned:\n"
        ));
        if self.returns_number {
            out.push_str(concat!(
                "    %valid = ",
                dyn_op_name!(NumberPair),
                " %result, %result\n\
                 \x20   cf.cond_br %valid, ^finish, ^mismatch\n\
                 \x20 ^mismatch:\n"
            ));
            let _ = writeln!(
                out,
                "    {dyn_op_throw_error} TypeError, \"{name} returned a non-number\"\n    cf.br ^error\n  ^finish:",
                dyn_op_throw_error = crate::dyn_ops::DynOp::ThrowError
            );
        }
        out.push_str("    func.call @tsllvm_rt_library_leave() : () -> ()\n");
        if self.returns_number {
            out.push_str(concat!(
                "    %native = ",
                dyn_op_name!(UnboxScalar),
                " %result : f64\n"
            ));
            function.return_value(out, "%native");
        } else {
            FunctionBuilder::return_void(out);
        }
        out.push_str(concat!(
            "  ^error:\n    ",
            dyn_op_name!(ReportException),
            "\n"
        ));
        FunctionBuilder::end(out, None);
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn export_wrappers_use_live_bindings_and_validate_signatures() {
        use std::path::Path;

        let path = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../../tests/e2e/tooling/c-library/library.mts");
        let source = std::fs::read_to_string(&path).unwrap();
        let (mlir, header) = crate::compile_library(&path, &source, &[]).unwrap();
        assert!(header.contains("double tsllvm_c_add(double);"));
        assert!(header.contains("void tsllvm_c_reset(double);"));
        assert!(mlir.contains("func.func @tsllvm_c_add(%arg0: f64) -> f64"));
        let (entry, wrapper) = mlir.split_once("func.func @tsllvm_c_add").unwrap();
        let (_, binding) = wrapper
            .split_once(concat!(dyn_op_name!(GlobalRef), " @"))
            .unwrap();
        let binding = binding.lines().next().unwrap();
        assert!(entry.contains(&format!(
            "{dyn_op_global} @{binding}",
            dyn_op_global = crate::dyn_ops::DynOp::Global
        )));
        let unsupported = source.replace("value: number", "value: string");
        assert!(
            crate::compile_library(&path, &unsupported, &[]).unwrap_err()[0]
                .contains("requires fixed, explicitly typed number parameters")
        );

        let scheduling = source.replace(
            "total += value;",
            "queueMicrotask(() => {}); total += value;",
        );
        assert!(
            crate::compile_library(&path, &scheduling, &[]).unwrap_err()[0]
                .contains("requires the Node dispatcher")
        );
    }
}
