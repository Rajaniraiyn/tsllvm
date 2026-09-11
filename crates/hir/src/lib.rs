//! Owned, resolved high-level representation of ECMAScript programs.
//!
//! This crate deliberately has no parser or backend dependency. Frontends
//! lower syntax into these nodes; analyses and execution backends consume
//! stable IDs instead of retaining pointers into a parser arena.

use std::fmt;

macro_rules! define_id {
    ($name:ident) => {
        #[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
        pub struct $name(u32);

        impl $name {
            #[must_use]
            pub fn from_index(index: usize) -> Self {
                Self(u32::try_from(index).expect("HIR contains more than u32::MAX nodes"))
            }

            #[must_use]
            pub const fn index(self) -> usize {
                self.0 as usize
            }
        }
    };
}

define_id!(ModuleId);
define_id!(ScopeId);
define_id!(BindingId);
define_id!(FunctionId);
define_id!(LabelId);
define_id!(StatementId);
define_id!(ExpressionId);

/// Byte range tied to its source module.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Span {
    pub module: ModuleId,
    pub start: u32,
    pub end: u32,
}

impl Span {
    #[must_use]
    pub const fn new(module: ModuleId, start: u32, end: u32) -> Self {
        Self { module, start, end }
    }
}

/// An owned program. Every cross-reference uses a stable typed ID.
#[derive(Debug, Default)]
pub struct Program {
    pub modules: Vec<Module>,
    pub scopes: Vec<Scope>,
    pub bindings: Vec<Binding>,
    pub functions: Vec<Function>,
    pub labels: Vec<Label>,
    pub statements: Vec<Statement>,
    pub expressions: Vec<Expression>,
}

impl Program {
    #[must_use]
    pub fn add_module(
        &mut self,
        path: String,
        source_len: u32,
        kind: SourceKind,
        scope: ScopeId,
        body: Vec<StatementId>,
    ) -> ModuleId {
        let id = ModuleId::from_index(self.modules.len());
        self.modules.push(Module {
            id,
            path,
            source_len,
            kind,
            scope,
            body,
        });
        id
    }

    #[must_use]
    pub fn add_scope(&mut self, scope: Scope) -> ScopeId {
        let id = ScopeId::from_index(self.scopes.len());
        self.scopes.push(scope);
        id
    }

    #[must_use]
    /// Add a binding and register it with its owning scope.
    ///
    /// # Panics
    ///
    /// Panics if the owning scope has not been added to this program.
    pub fn add_binding(&mut self, binding: Binding) -> BindingId {
        let id = BindingId::from_index(self.bindings.len());
        self.scopes
            .get_mut(binding.scope.index())
            .expect("binding owner must be added before the binding")
            .bindings
            .push(id);
        self.bindings.push(binding);
        id
    }

    #[must_use]
    pub fn add_function(&mut self, function: Function) -> FunctionId {
        let id = FunctionId::from_index(self.functions.len());
        self.functions.push(function);
        id
    }

    #[must_use]
    pub fn add_label(&mut self, label: Label) -> LabelId {
        let id = LabelId::from_index(self.labels.len());
        self.labels.push(label);
        id
    }

    #[must_use]
    pub fn add_statement(&mut self, statement: Statement) -> StatementId {
        let id = StatementId::from_index(self.statements.len());
        self.statements.push(statement);
        id
    }

    #[must_use]
    pub fn add_expression(&mut self, expression: Expression) -> ExpressionId {
        let id = ExpressionId::from_index(self.expressions.len());
        self.expressions.push(expression);
        id
    }

    /// Check graph integrity before another compiler phase consumes this HIR.
    ///
    /// # Errors
    ///
    /// Returns an error when an ID is out of range or an ownership relation is
    /// inconsistent.
    pub fn verify(&self) -> Result<(), VerifyError> {
        for (index, module) in self.modules.iter().enumerate() {
            if module.id.index() != index {
                return Err(VerifyError::new("module ID does not match its arena index"));
            }
            self.require_scope(module.scope, "module scope")?;
            let scope = &self.scopes[module.scope.index()];
            if scope.kind != ScopeKind::Module || scope.parent.is_some() {
                return Err(VerifyError::new("module must own a root module scope"));
            }
            for statement in &module.body {
                self.require_statement(*statement, "module body")?;
                if self.statements[statement.index()].span.module != module.id {
                    return Err(VerifyError::new("module body contains a foreign statement"));
                }
            }
        }

        for (index, scope) in self.scopes.iter().enumerate() {
            if let Some(parent) = scope.parent {
                self.require_scope(parent, "scope parent")?;
                if parent.index() >= index {
                    return Err(VerifyError::new("scope parent must precede its child"));
                }
            }
            for binding in &scope.bindings {
                self.require_binding(*binding, "scope binding")?;
                if self.bindings[binding.index()].scope != ScopeId::from_index(index) {
                    return Err(VerifyError::new("binding is listed by the wrong scope"));
                }
            }
        }

        for binding in &self.bindings {
            self.require_scope(binding.scope, "binding owner")?;
            self.verify_span(binding.span)?;
        }

        for function in &self.functions {
            self.verify_span(function.span)?;
            self.require_scope(function.scope, "function scope")?;
            self.require_statement(function.body, "function body")?;
            if let Some(binding) = function.binding {
                self.require_binding(binding, "function binding")?;
                if self.bindings[binding.index()].kind != BindingKind::Function {
                    return Err(VerifyError::new("function binding has the wrong kind"));
                }
            }
            for parameter in &function.parameters {
                self.require_binding(*parameter, "function parameter")?;
                let binding = &self.bindings[parameter.index()];
                if binding.scope != function.scope {
                    return Err(VerifyError::new("parameter is owned by the wrong scope"));
                }
                if binding.kind != BindingKind::Parameter {
                    return Err(VerifyError::new(
                        "function parameter has the wrong binding kind",
                    ));
                }
            }
        }

        for label in &self.labels {
            self.verify_span(label.span)?;
            self.require_scope(label.scope, "label scope")?;
            let target = label
                .target
                .ok_or_else(|| VerifyError::new("label has no target"))?;
            self.require_statement(target, "label target")?;
        }

        for statement in &self.statements {
            self.verify_span(statement.span)?;
            self.require_scope(statement.scope, "statement scope")?;
            self.verify_statement(statement)?;
        }
        for expression in &self.expressions {
            self.verify_span(expression.span)?;
            self.require_scope(expression.scope, "expression scope")?;
            self.verify_expression(expression)?;
        }
        Ok(())
    }

    fn verify_statement(&self, statement: &Statement) -> Result<(), VerifyError> {
        match &statement.kind {
            StatementKind::Empty | StatementKind::Break(None) | StatementKind::Continue(None) => {}
            StatementKind::Break(Some(label)) => {
                self.require_label(*label, "break label")?;
            }
            StatementKind::Continue(Some(label)) => {
                self.require_label(*label, "continue label")?;
                let target = self.labels[label.index()].target.expect("verified above");
                if !self.is_iteration_statement(target) {
                    return Err(VerifyError::new(
                        "continue label does not target an iteration statement",
                    ));
                }
            }
            StatementKind::Expression(expression) | StatementKind::Throw(expression) => {
                self.require_expression(*expression, "statement expression")?;
            }
            StatementKind::Block(statements) => {
                for child in statements {
                    self.require_statement(*child, "block child")?;
                }
            }
            StatementKind::Variable { binding, init } => {
                self.require_binding(*binding, "variable binding")?;
                if let Some(expression) = init {
                    self.require_expression(*expression, "variable initializer")?;
                }
            }
            StatementKind::Return(expression) => {
                if let Some(expression) = expression {
                    self.require_expression(*expression, "return value")?;
                }
            }
            StatementKind::If {
                test,
                consequent,
                alternate,
            } => {
                self.require_expression(*test, "if test")?;
                self.require_statement(*consequent, "if consequent")?;
                if let Some(alternate) = alternate {
                    self.require_statement(*alternate, "if alternate")?;
                }
            }
            StatementKind::While { test, body } => {
                self.require_expression(*test, "while test")?;
                self.require_statement(*body, "while body")?;
            }
            StatementKind::For {
                init,
                test,
                update,
                body,
            } => {
                for statement in init {
                    self.require_statement(*statement, "for initializer")?;
                }
                if let Some(test) = test {
                    self.require_expression(*test, "for test")?;
                }
                if let Some(update) = update {
                    self.require_expression(*update, "for update")?;
                }
                self.require_statement(*body, "for body")?;
            }
            StatementKind::Function(function) => {
                self.require_function(*function, "function declaration")?;
            }
            StatementKind::Labeled { label, body } => {
                self.require_label(*label, "labeled statement")?;
                self.require_statement(*body, "labeled body")?;
                if self.labels[label.index()].target != Some(*body) {
                    return Err(VerifyError::new("label target differs from its body"));
                }
            }
            StatementKind::Try {
                body,
                catch,
                finally,
            } => self.verify_try(*body, catch.as_ref(), *finally)?,
        }
        Ok(())
    }

    fn verify_try(
        &self,
        body: StatementId,
        catch: Option<&CatchClause>,
        finally: Option<StatementId>,
    ) -> Result<(), VerifyError> {
        self.require_statement(body, "try body")?;
        if let Some(catch) = catch {
            self.verify_span(catch.span)?;
            self.require_scope(catch.scope, "catch scope")?;
            if self.scopes[catch.scope.index()].kind != ScopeKind::Catch {
                return Err(VerifyError::new("catch owns a non-catch scope"));
            }
            if let Some(binding) = catch.binding {
                self.require_binding(binding, "catch binding")?;
                let binding = &self.bindings[binding.index()];
                if binding.kind != BindingKind::Catch
                    || !self.is_scope_ancestor(catch.scope, binding.scope)
                {
                    return Err(VerifyError::new("catch binding has inconsistent ownership"));
                }
            }
            self.require_statement(catch.body, "catch body")?;
        }
        if let Some(finally) = finally {
            self.require_statement(finally, "finally body")?;
        }
        if catch.is_none() && finally.is_none() {
            return Err(VerifyError::new("try has neither catch nor finally"));
        }
        Ok(())
    }

    fn verify_expression(&self, expression: &Expression) -> Result<(), VerifyError> {
        match &expression.kind {
            ExpressionKind::Undefined
            | ExpressionKind::Null
            | ExpressionKind::Boolean(_)
            | ExpressionKind::Number(_)
            | ExpressionKind::String(_) => {}
            ExpressionKind::Binding(reference) => {
                self.require_scope(reference.scope, "reference scope")?;
                if reference.scope != expression.scope {
                    return Err(VerifyError::new(
                        "reference scope differs from its expression scope",
                    ));
                }
                match &reference.target {
                    BindingReference::Local(binding) => {
                        self.require_binding(*binding, "local reference")?;
                        if !self.is_scope_ancestor(
                            self.bindings[binding.index()].scope,
                            reference.scope,
                        ) {
                            return Err(VerifyError::new(
                                "local reference resolves outside its lexical ancestors",
                            ));
                        }
                    }
                    BindingReference::Global(name) => {
                        if name.is_empty() {
                            return Err(VerifyError::new("global reference has an empty name"));
                        }
                    }
                }
            }
            ExpressionKind::Unary { argument, .. } => {
                self.require_expression(*argument, "unary argument")?;
            }
            ExpressionKind::Binary { left, right, .. }
            | ExpressionKind::Logical { left, right, .. } => {
                self.require_expression(*left, "left operand")?;
                self.require_expression(*right, "right operand")?;
            }
            ExpressionKind::Assign { target, value, .. } => {
                self.require_expression(*target, "assignment target")?;
                self.require_expression(*value, "assignment value")?;
                self.verify_write_target(*target)?;
            }
            ExpressionKind::Call { callee, arguments } => {
                self.require_expression(*callee, "call target")?;
                self.verify_call_arguments(arguments)?;
            }
            ExpressionKind::Function(function) => {
                self.require_function(*function, "function expression")?;
            }
            ExpressionKind::Member {
                object, property, ..
            } => {
                self.require_expression(*object, "member object")?;
                if let MemberProperty::Computed(property) = property {
                    self.require_expression(*property, "computed member property")?;
                }
            }
            ExpressionKind::Update { target, .. } => {
                self.require_expression(*target, "update target")?;
                self.verify_write_target(*target)?;
            }
            ExpressionKind::Conditional {
                test,
                consequent,
                alternate,
            } => {
                self.require_expression(*test, "conditional test")?;
                self.require_expression(*consequent, "conditional consequent")?;
                self.require_expression(*alternate, "conditional alternate")?;
            }
            ExpressionKind::Sequence(expressions) => {
                if expressions.is_empty() {
                    return Err(VerifyError::new("sequence expression is empty"));
                }
                for expression in expressions {
                    self.require_expression(*expression, "sequence item")?;
                }
            }
            ExpressionKind::Array(elements) => self.verify_array_elements(elements)?,
            ExpressionKind::Object(elements) => self.verify_object_elements(elements)?,
        }
        Ok(())
    }

    fn verify_call_arguments(&self, arguments: &[CallArgument]) -> Result<(), VerifyError> {
        for argument in arguments {
            let expression = match argument {
                CallArgument::Value(expression) | CallArgument::Spread(expression) => *expression,
            };
            self.require_expression(expression, "call argument")?;
        }
        Ok(())
    }

    fn verify_array_elements(&self, elements: &[ArrayElement]) -> Result<(), VerifyError> {
        for element in elements {
            match element {
                ArrayElement::Value(expression) | ArrayElement::Spread(expression) => {
                    self.require_expression(*expression, "array element")?;
                }
                ArrayElement::Hole(span) => self.verify_span(*span)?,
            }
        }
        Ok(())
    }

    fn verify_object_elements(&self, elements: &[ObjectElement]) -> Result<(), VerifyError> {
        for element in elements {
            match element {
                ObjectElement::Property { key, value, .. } => {
                    if let ObjectKey::Computed(expression) = key {
                        self.require_expression(*expression, "object property key")?;
                    }
                    self.require_expression(*value, "object property value")?;
                }
                ObjectElement::Spread(expression) => {
                    self.require_expression(*expression, "object spread")?;
                }
            }
        }
        Ok(())
    }

    fn require_scope(&self, id: ScopeId, context: &'static str) -> Result<(), VerifyError> {
        require_index(id.index(), self.scopes.len(), context)
    }

    fn require_binding(&self, id: BindingId, context: &'static str) -> Result<(), VerifyError> {
        require_index(id.index(), self.bindings.len(), context)
    }

    fn require_function(&self, id: FunctionId, context: &'static str) -> Result<(), VerifyError> {
        require_index(id.index(), self.functions.len(), context)
    }

    fn require_label(&self, id: LabelId, context: &'static str) -> Result<(), VerifyError> {
        require_index(id.index(), self.labels.len(), context)
    }

    fn require_statement(&self, id: StatementId, context: &'static str) -> Result<(), VerifyError> {
        require_index(id.index(), self.statements.len(), context)
    }

    fn require_expression(
        &self,
        id: ExpressionId,
        context: &'static str,
    ) -> Result<(), VerifyError> {
        require_index(id.index(), self.expressions.len(), context)
    }

    fn verify_span(&self, span: Span) -> Result<(), VerifyError> {
        let Some(module) = self.modules.get(span.module.index()) else {
            return Err(VerifyError::new("span refers to an unknown module"));
        };
        if span.start > span.end || span.end > module.source_len {
            return Err(VerifyError::new("span lies outside its source module"));
        }
        Ok(())
    }

    fn is_scope_ancestor(&self, ancestor: ScopeId, mut scope: ScopeId) -> bool {
        loop {
            if scope == ancestor {
                return true;
            }
            let Some(parent) = self.scopes[scope.index()].parent else {
                return false;
            };
            scope = parent;
        }
    }

    fn verify_write_target(&self, target: ExpressionId) -> Result<(), VerifyError> {
        if matches!(
            &self.expressions[target.index()].kind,
            ExpressionKind::Binding(Reference {
                access: ReferenceAccess::Write | ReferenceAccess::ReadWrite,
                ..
            }) | ExpressionKind::Member { .. }
        ) {
            Ok(())
        } else {
            Err(VerifyError::new("target is not a write reference"))
        }
    }

    fn is_iteration_statement(&self, statement: StatementId) -> bool {
        match &self.statements[statement.index()].kind {
            StatementKind::While { .. } | StatementKind::For { .. } => true,
            StatementKind::Labeled { body, .. } => self.is_iteration_statement(*body),
            _ => false,
        }
    }
}

fn require_index(index: usize, len: usize, context: &'static str) -> Result<(), VerifyError> {
    if index < len {
        Ok(())
    } else {
        Err(VerifyError::new(context))
    }
}

#[derive(Debug)]
pub struct Module {
    pub id: ModuleId,
    pub path: String,
    pub source_len: u32,
    pub kind: SourceKind,
    pub scope: ScopeId,
    pub body: Vec<StatementId>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SourceKind {
    Script,
    Module,
}

#[derive(Debug)]
pub struct Scope {
    pub parent: Option<ScopeId>,
    pub kind: ScopeKind,
    pub flags: ScopeFlags,
    pub bindings: Vec<BindingId>,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct ScopeFlags {
    pub strict: bool,
    pub direct_eval: bool,
    pub with: bool,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ScopeKind {
    Module,
    Function,
    Block,
    Class,
    Catch,
}

#[derive(Debug)]
pub struct Binding {
    pub name: String,
    pub span: Span,
    pub scope: ScopeId,
    pub kind: BindingKind,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum BindingKind {
    Var,
    Let,
    Const,
    Parameter,
    Function,
    Class,
    Import,
    Catch,
}

#[derive(Debug)]
pub struct Function {
    pub name: Option<String>,
    pub span: Span,
    pub scope: ScopeId,
    pub binding: Option<BindingId>,
    pub parameters: Vec<BindingId>,
    pub body: StatementId,
    pub flags: FunctionFlags,
}

#[derive(Debug)]
pub struct Label {
    pub name: String,
    pub span: Span,
    pub scope: ScopeId,
    pub target: Option<StatementId>,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct FunctionFlags {
    pub async_: bool,
    pub generator: bool,
    pub arrow: bool,
}

#[derive(Debug)]
pub struct Statement {
    pub span: Span,
    pub scope: ScopeId,
    pub kind: StatementKind,
}

#[derive(Debug)]
pub enum StatementKind {
    Empty,
    Expression(ExpressionId),
    Block(Vec<StatementId>),
    Variable {
        binding: BindingId,
        init: Option<ExpressionId>,
    },
    Return(Option<ExpressionId>),
    If {
        test: ExpressionId,
        consequent: StatementId,
        alternate: Option<StatementId>,
    },
    While {
        test: ExpressionId,
        body: StatementId,
    },
    For {
        init: Vec<StatementId>,
        test: Option<ExpressionId>,
        update: Option<ExpressionId>,
        body: StatementId,
    },
    Function(FunctionId),
    Labeled {
        label: LabelId,
        body: StatementId,
    },
    Try {
        body: StatementId,
        catch: Option<CatchClause>,
        finally: Option<StatementId>,
    },
    Throw(ExpressionId),
    Break(Option<LabelId>),
    Continue(Option<LabelId>),
}

#[derive(Debug)]
pub struct CatchClause {
    pub span: Span,
    pub scope: ScopeId,
    pub binding: Option<BindingId>,
    pub body: StatementId,
}

#[derive(Debug)]
pub struct Expression {
    pub span: Span,
    pub scope: ScopeId,
    pub kind: ExpressionKind,
}

#[derive(Debug)]
pub enum ExpressionKind {
    Undefined,
    Null,
    Boolean(bool),
    Number(f64),
    String(String),
    Binding(Reference),
    Unary {
        operator: UnaryOperator,
        argument: ExpressionId,
    },
    Binary {
        operator: BinaryOperator,
        left: ExpressionId,
        right: ExpressionId,
    },
    Logical {
        operator: LogicalOperator,
        left: ExpressionId,
        right: ExpressionId,
    },
    Assign {
        operator: AssignmentOperator,
        target: ExpressionId,
        value: ExpressionId,
    },
    Call {
        callee: ExpressionId,
        arguments: Vec<CallArgument>,
    },
    Function(FunctionId),
    Member {
        object: ExpressionId,
        property: MemberProperty,
        optional: bool,
    },
    Update {
        operator: UpdateOperator,
        target: ExpressionId,
        prefix: bool,
    },
    Conditional {
        test: ExpressionId,
        consequent: ExpressionId,
        alternate: ExpressionId,
    },
    Sequence(Vec<ExpressionId>),
    Array(Vec<ArrayElement>),
    Object(Vec<ObjectElement>),
}

#[derive(Debug)]
pub enum CallArgument {
    Value(ExpressionId),
    Spread(ExpressionId),
}

#[derive(Debug)]
pub enum ArrayElement {
    Value(ExpressionId),
    Spread(ExpressionId),
    Hole(Span),
}

#[derive(Debug)]
pub enum ObjectElement {
    Property {
        key: ObjectKey,
        value: ExpressionId,
        kind: PropertyKind,
        method: bool,
        shorthand: bool,
    },
    Spread(ExpressionId),
}

#[derive(Debug)]
pub enum ObjectKey {
    Static(String),
    Computed(ExpressionId),
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PropertyKind {
    Init,
    Get,
    Set,
}

#[derive(Debug)]
pub enum MemberProperty {
    Static(String),
    Computed(ExpressionId),
}

#[derive(Debug)]
pub enum BindingReference {
    Local(BindingId),
    Global(String),
}

#[derive(Debug)]
pub struct Reference {
    pub target: BindingReference,
    pub scope: ScopeId,
    pub access: ReferenceAccess,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ReferenceAccess {
    Read,
    Write,
    ReadWrite,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum UnaryOperator {
    Plus,
    Minus,
    Not,
    BitwiseNot,
    Typeof,
    Void,
    Delete,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum BinaryOperator {
    Add,
    Subtract,
    Multiply,
    Divide,
    Remainder,
    Exponent,
    Equal,
    NotEqual,
    StrictEqual,
    StrictNotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    BitAnd,
    BitOr,
    BitXor,
    ShiftLeft,
    ShiftRight,
    ShiftRightUnsigned,
    In,
    Instanceof,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LogicalOperator {
    And,
    Or,
    Nullish,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AssignmentOperator {
    Assign,
    Add,
    Subtract,
    Multiply,
    Divide,
    Remainder,
    Exponent,
    ShiftLeft,
    ShiftRight,
    ShiftRightUnsigned,
    BitOr,
    BitXor,
    BitAnd,
    LogicalOr,
    LogicalAnd,
    Nullish,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum UpdateOperator {
    Increment,
    Decrement,
}

#[derive(Debug, Eq, PartialEq)]
pub struct VerifyError {
    message: &'static str,
}

impl VerifyError {
    const fn new(message: &'static str) -> Self {
        Self { message }
    }
}

impl fmt::Display for VerifyError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.message)
    }
}

impl std::error::Error for VerifyError {}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn verifies_a_resolved_function() {
        let mut program = Program::default();
        let module_scope = program.add_scope(Scope {
            parent: None,
            kind: ScopeKind::Module,
            flags: ScopeFlags::default(),
            bindings: Vec::new(),
        });
        let function_scope = program.add_scope(Scope {
            parent: Some(module_scope),
            kind: ScopeKind::Function,
            flags: ScopeFlags::default(),
            bindings: Vec::new(),
        });
        let module = program.add_module(
            "test.ts".into(),
            36,
            SourceKind::Module,
            module_scope,
            Vec::new(),
        );
        let binding = program.add_binding(Binding {
            name: "answer".into(),
            span: Span::new(module, 9, 15),
            scope: function_scope,
            kind: BindingKind::Parameter,
        });
        let reference = program.add_expression(Expression {
            span: Span::new(module, 27, 33),
            scope: function_scope,
            kind: ExpressionKind::Binding(Reference {
                target: BindingReference::Local(binding),
                scope: function_scope,
                access: ReferenceAccess::Read,
            }),
        });
        let return_statement = program.add_statement(Statement {
            span: Span::new(module, 20, 34),
            scope: function_scope,
            kind: StatementKind::Return(Some(reference)),
        });
        let body = program.add_statement(Statement {
            span: Span::new(module, 18, 36),
            scope: function_scope,
            kind: StatementKind::Block(vec![return_statement]),
        });
        let function = program.add_function(Function {
            name: Some("identity".into()),
            span: Span::new(module, 0, 36),
            scope: function_scope,
            binding: None,
            parameters: vec![binding],
            body,
            flags: FunctionFlags::default(),
        });
        let declaration = program.add_statement(Statement {
            span: Span::new(module, 0, 36),
            scope: module_scope,
            kind: StatementKind::Function(function),
        });
        program.modules[module.index()].body.push(declaration);

        assert_eq!(module.index(), 0);
        assert_eq!(program.verify(), Ok(()));
    }

    #[test]
    fn rejects_cross_scope_parameter_ownership() {
        let mut program = Program::default();
        let outer = program.add_scope(Scope {
            parent: None,
            kind: ScopeKind::Module,
            flags: ScopeFlags::default(),
            bindings: Vec::new(),
        });
        let function_scope = program.add_scope(Scope {
            parent: Some(outer),
            kind: ScopeKind::Function,
            flags: ScopeFlags::default(),
            bindings: Vec::new(),
        });
        let module = program.add_module("test.ts".into(), 0, SourceKind::Module, outer, Vec::new());
        let binding = program.add_binding(Binding {
            name: "wrong".into(),
            span: Span::new(module, 0, 0),
            scope: outer,
            kind: BindingKind::Parameter,
        });
        let body = program.add_statement(Statement {
            span: Span::new(module, 0, 0),
            scope: function_scope,
            kind: StatementKind::Block(Vec::new()),
        });
        let _ = program.add_function(Function {
            name: None,
            span: Span::new(module, 0, 0),
            scope: function_scope,
            binding: None,
            parameters: vec![binding],
            body,
            flags: FunctionFlags::default(),
        });

        assert_eq!(
            program.verify(),
            Err(VerifyError::new("parameter is owned by the wrong scope"))
        );
    }

    #[test]
    fn rejects_out_of_range_spans() {
        let mut program = Program::default();
        let scope = program.add_scope(Scope {
            parent: None,
            kind: ScopeKind::Module,
            flags: ScopeFlags::default(),
            bindings: Vec::new(),
        });
        let module = program.add_module("test.ts".into(), 3, SourceKind::Module, scope, Vec::new());
        let expression = program.add_expression(Expression {
            span: Span::new(module, 0, 4),
            scope,
            kind: ExpressionKind::Number(1.0),
        });
        let statement = program.add_statement(Statement {
            span: Span::new(module, 0, 3),
            scope,
            kind: StatementKind::Expression(expression),
        });
        program.modules[module.index()].body.push(statement);

        assert_eq!(
            program.verify(),
            Err(VerifyError::new("span lies outside its source module"))
        );
    }
}
