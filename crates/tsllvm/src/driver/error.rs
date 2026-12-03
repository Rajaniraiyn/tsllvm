use std::fmt::Display;
use std::path::Path;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BuildStage {
    Usage,
    Io,
    Frontend,
    Runtime,
    Backend,
    Archive,
    Link,
}

#[derive(Debug)]
pub struct BuildError {
    pub stage: BuildStage,
    pub status: u8,
    pub message: String,
}

impl BuildStage {
    pub(super) fn error(self, detail: impl Display) -> BuildError {
        let (status, message) = match self {
            Self::Usage => (2, format!("error[TSL0001]: {detail}")),
            Self::Io => (2, format!("error[TSL0002]: {detail}")),
            Self::Frontend => (1, detail.to_string()),
            Self::Runtime => (1, format!("error[TSL2002]: runtime bitcode: {detail}")),
            Self::Backend => (
                1,
                format!("error[TSL2003]: native code generation: {detail}"),
            ),
            Self::Archive => (1, format!("error[TSL2004]: archive: {detail}")),
            Self::Link => (1, format!("error[TSL2004]: link: {detail}")),
        };
        BuildError {
            stage: self,
            status,
            message,
        }
    }

    pub(super) fn path_error(self, path: &Path, error: impl Display) -> BuildError {
        self.error(format_args!("{}: {error}", path.display()))
    }
}
