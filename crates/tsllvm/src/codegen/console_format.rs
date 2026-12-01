// Unknown format strings can consume any trailing argument with %o.
pub(super) fn hidden_argument_indices(format: Option<&[u8]>, count: usize) -> Vec<usize> {
    let Some(format) = format else {
        return (1..count).collect();
    };
    let mut hidden = Vec::new();
    let mut index = 1;
    let mut bytes = format.iter().copied();
    while index < count {
        let Some(byte) = bytes.next() else {
            break;
        };
        if byte != b'%' {
            continue;
        }
        match bytes.next() {
            Some(b'o') => {
                hidden.push(index);
                index += 1;
            }
            Some(b'd' | b'i' | b'f' | b'j' | b's' | b'O' | b'c') => index += 1,
            _ => {}
        }
    }
    hidden
}
