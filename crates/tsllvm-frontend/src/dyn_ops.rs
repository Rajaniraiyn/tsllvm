use std::fmt;

// The frontend builds textual assembly. A typed opcode supplies the ODS name
// while the surrounding code writes the operands, attributes, and types.
macro_rules! define_dyn_ops {
    ($($variant:ident => $name:literal,)+) => {
        // Some fixed assembly fragments are assembled in a const context.
        macro_rules! dyn_op_name {
            $(($variant) => { $name };)+
        }

        // The ODS also defines ops used only by backend passes and tools.
        #[allow(dead_code)]
        #[derive(Clone, Copy)]
        pub(crate) enum DynOp {
            $($variant,)+
        }

        impl DynOp {
            pub(crate) const fn name(self) -> &'static str {
                match self {
                    $(Self::$variant => $name,)+
                }
            }
        }
    };
}

include!("../../build_support/generated/dyn_ops.rs");

impl fmt::Display for DynOp {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.name())
    }
}
