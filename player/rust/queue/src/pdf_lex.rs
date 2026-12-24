//! PDF tokens and values (ISO 32000-1, 7.2 and 7.3). Values stay slices of
//! the caller's buffer: nothing is copied, unescaped or allocated here.
//! Real numbers are 48.16 fixed point, the ARM9 has no floating point unit.

pub type Fx = i64;
pub const ONE: Fx = 65536;

pub fn mul(a: Fx, b: Fx) -> Fx {
    a.wrapping_mul(b) >> 16
}
/// Coordinates and scales of a damaged file must not leave the safe range.
pub fn keep(v: Fx) -> Fx {
    v.clamp(-(1 << 38), 1 << 38)
}

pub fn blank(c: u8) -> bool {
    matches!(c, 0 | 9 | 10 | 12 | 13 | 32)
}
pub fn delim(c: u8) -> bool {
    blank(c) || b"()<>[]{}/%".contains(&c)
}
pub fn number(s: &[u8]) -> Option<usize> {
    if s.is_empty() || s.len() > 10 {
        return None;
    }
    let mut n = 0usize;
    for &c in s {
        if !c.is_ascii_digit() {
            return None;
        }
        n = n.checked_mul(10)?.checked_add((c - b'0') as usize)?;
    }
    Some(n)
}
pub fn fixed(s: &[u8]) -> Option<Fx> {
    let mut i = 0;
    let mut minus = false;
    while let Some(b'+' | b'-') = s.get(i) {
        minus |= s[i] == b'-';
        i += 1;
    }
    let (mut whole, mut part, mut scale, mut digits) = (0i64, 0i64, 1i64, 0);
    let mut dot = false;
    while let Some(&c) = s.get(i) {
        match c {
            b'0'..=b'9' => {
                let d = (c - b'0') as i64;
                if !dot {
                    whole = (whole * 10 + d).min(1 << 30);
                } else if scale < 1_000_000 {
                    part = part * 10 + d;
                    scale *= 10;
                }
                digits += 1;
            }
            b'.' if !dot => dot = true,
            // "0.00-35" and "1.2e-5" occur in the wild: keep the front part.
            _ if digits > 0 => break,
            _ => return None,
        }
        i += 1;
    }
    if digits == 0 && !dot {
        return None;
    }
    let mut v = whole << 16;
    if part != 0 {
        // Up to six digits: a 32-bit division is enough.
        v += (((part as u32 as u64) << 16) / scale as u64) as i64;
    }
    Some(if minus { -v } else { v })
}
pub fn hex(c: u8) -> Option<u8> {
    match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(c - b'a' + 10),
        b'A'..=b'F' => Some(c - b'A' + 10),
        _ => None,
    }
}

#[derive(Clone, Copy)]
pub struct Tokens<'a>(pub &'a [u8]);
impl<'a> Tokens<'a> {
    pub fn skip(&mut self) {
        let s = self.0;
        let mut n = 0;
        while let Some(&c) = s.get(n) {
            if blank(c) {
                n += 1;
            } else if c == b'%' {
                while n < s.len() && s[n] != 10 && s[n] != 13 {
                    n += 1;
                }
            } else {
                break;
            }
        }
        self.0 = &s[n..];
    }
    pub fn next(&mut self) -> Option<&'a [u8]> {
        self.skip();
        let s = self.0;
        let c = *s.first()?;
        let mut n = 1;
        if (c == b'<' || c == b'>') && s.get(1) == Some(&c) {
            n = 2;
        } else if c == b'<' {
            n = s.iter().position(|&v| v == b'>')? + 1;
        } else if c == b'(' {
            let mut depth = 1usize;
            while depth != 0 {
                match *s.get(n)? {
                    b'\\' => n += 1,
                    b'(' => depth += 1,
                    b')' => depth -= 1,
                    _ => {}
                }
                n += 1;
            }
            if n > s.len() {
                return None;
            }
        } else if !delim(c) || c == b'/' {
            while n < s.len() && !delim(s[n]) {
                n += 1;
            }
        }
        self.0 = &s[n..];
        Some(&s[..n])
    }
    fn nested(&mut self) -> Option<()> {
        let mut depth = 1;
        while depth > 0 {
            match self.next()? {
                b"[" | b"<<" => depth += 1,
                b"]" | b">>" => depth -= 1,
                _ => {}
            }
            if depth > 24 {
                return None;
            }
        }
        Some(())
    }
    /// One value of a file body. "7 0 R" is a single value.
    pub fn value(&mut self) -> Option<&'a [u8]> {
        self.skip();
        let s = self.0;
        let first = self.next()?;
        if matches!(first, b"[" | b"<<") {
            self.nested()?;
        } else if first[0].is_ascii_digit() && number(first).is_some() {
            let mut probe = *self;
            if probe
                .next()
                .is_some_and(|t| t[0].is_ascii_digit() && number(t).is_some())
                && probe.next() == Some(b"R")
            {
                *self = probe;
            }
        }
        Some(&s[..s.len() - self.0.len()])
    }
    /// One operand or operator of a content stream, where references do not occur.
    pub fn operand(&mut self) -> Option<&'a [u8]> {
        self.skip();
        let s = self.0;
        let first = self.next()?;
        if matches!(first, b"[" | b"<<") {
            self.nested()?;
        }
        Some(&s[..s.len() - self.0.len()])
    }
    pub fn take(&mut self, expected: &[u8]) -> Option<()> {
        (self.next()? == expected).then_some(())
    }
}

/// The object number of an indirect reference. Generations are not compared:
/// the newest cross-reference entry wins.
pub fn reference(value: &[u8]) -> Option<usize> {
    if !value.ends_with(b"R") {
        return None;
    }
    let mut t = Tokens(value);
    let id = number(t.next()?)?;
    number(t.next()?)?;
    t.take(b"R")?;
    (t.0.is_empty() && id > 0 && id < super::OBJECTS).then_some(id)
}

/// Compares names, "/A#42" is the same as "/AB".
pub fn same(a: &[u8], b: &[u8]) -> bool {
    if a == b {
        return true;
    }
    if !a.contains(&b'#') && !b.contains(&b'#') {
        return false;
    }
    let (mut a, mut b) = (a, b);
    loop {
        match (letter(&mut a), letter(&mut b)) {
            (None, None) => return true,
            (x, y) if x != y => return false,
            _ => {}
        }
    }
}
fn letter(s: &mut &[u8]) -> Option<u8> {
    let (&c, rest) = s.split_first()?;
    *s = rest;
    if c == b'#' && rest.len() >= 2 {
        if let (Some(hi), Some(lo)) = (hex(rest[0]), hex(rest[1])) {
            *s = &rest[2..];
            return Some(hi << 4 | lo);
        }
    }
    Some(c)
}

/// A dictionary entry. Entries in front of a cut or damaged part are found.
pub fn get<'a>(dict: &'a [u8], name: &[u8]) -> Option<&'a [u8]> {
    let mut t = Tokens(dict);
    t.take(b"<<")?;
    loop {
        let key = t.next()?;
        if !key.starts_with(b"/") {
            return None;
        }
        let val = t.value()?;
        if val == b">>" {
            return None;
        }
        if same(key, name) {
            return Some(val);
        }
    }
}
pub fn count(dict: &[u8], name: &[u8]) -> Option<usize> {
    let v = get(dict, name)?;
    number(v).or_else(|| usize::try_from(fixed(v)? >> 16).ok())
}

/// Bytes of a string token, (literal) or <hex>, without a copy.
pub struct Bytes<'a> {
    s: &'a [u8],
    hex: bool,
}
pub fn bytes(token: &[u8]) -> Bytes<'_> {
    let hex = token.first() == Some(&b'<');
    let n = token.len();
    Bytes {
        s: if n >= 2 { &token[1..n - 1] } else { &[] },
        hex,
    }
}
impl Iterator for Bytes<'_> {
    type Item = u8;
    fn next(&mut self) -> Option<u8> {
        if self.hex {
            let mut hi = None;
            loop {
                let Some((&c, rest)) = self.s.split_first() else {
                    return hi.map(|h| h << 4);
                };
                self.s = rest;
                if let Some(v) = hex(c) {
                    if let Some(h) = hi {
                        return Some(h << 4 | v);
                    }
                    hi = Some(v);
                }
            }
        }
        loop {
            let (&c, rest) = self.s.split_first()?;
            self.s = rest;
            if c == b'\r' {
                self.s = rest.strip_prefix(b"\n").unwrap_or(rest);
                return Some(b'\n');
            }
            if c != b'\\' {
                return Some(c);
            }
            let (&c, rest) = rest.split_first()?;
            self.s = rest;
            return Some(match c {
                b'0'..=b'7' => {
                    let mut v = c - b'0';
                    for _ in 0..2 {
                        match self.s.first() {
                            Some(&d @ b'0'..=b'7') => {
                                v = v << 3 | (d - b'0');
                                self.s = &self.s[1..];
                            }
                            _ => break,
                        }
                    }
                    v
                }
                b'\n' => continue,
                b'\r' => {
                    self.s = rest.strip_prefix(b"\n").unwrap_or(rest);
                    continue;
                }
                b'n' => 10,
                b'r' => 13,
                b't' => 9,
                b'b' => 8,
                b'f' => 12,
                _ => c,
            });
        }
    }
}

/// Text matrices and the CTM: x' = ax + cy + e, y' = bx + dy + f.
#[derive(Clone, Copy)]
#[repr(C)]
pub struct Matrix {
    pub a: Fx,
    pub b: Fx,
    pub c: Fx,
    pub d: Fx,
    pub e: Fx,
    pub f: Fx,
}
impl Matrix {
    pub const UNIT: Matrix = Matrix {
        a: ONE,
        b: 0,
        c: 0,
        d: ONE,
        e: 0,
        f: 0,
    };
    /// self is applied first, then m.
    pub fn then(&self, m: &Matrix) -> Matrix {
        Matrix {
            a: keep(mul(self.a, m.a) + mul(self.b, m.c)),
            b: keep(mul(self.a, m.b) + mul(self.b, m.d)),
            c: keep(mul(self.c, m.a) + mul(self.d, m.c)),
            d: keep(mul(self.c, m.b) + mul(self.d, m.d)),
            e: keep(mul(self.e, m.a) + mul(self.f, m.c) + m.e),
            f: keep(mul(self.e, m.b) + mul(self.f, m.d) + m.f),
        }
    }
    pub fn at(&self, x: Fx, y: Fx) -> (Fx, Fx) {
        (
            keep(mul(x, self.a) + mul(y, self.c) + self.e),
            keep(mul(x, self.b) + mul(y, self.d) + self.f),
        )
    }
    pub fn shift(&self, x: Fx, y: Fx) -> Matrix {
        let (e, f) = self.at(x, y);
        Matrix { e, f, ..*self }
    }
}

pub fn root(v: u64) -> u64 {
    if v == 0 {
        return 0;
    }
    let mut r = 0u64;
    let mut bit = 1u64 << ((63 - v.leading_zeros()) & !1);
    let mut v = v;
    while bit != 0 {
        if v >= r + bit {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    r
}
/// Length of a vector.
pub fn length(x: Fx, y: Fx) -> Fx {
    if y == 0 {
        return x.abs();
    }
    if x == 0 {
        return y.abs();
    }
    let (x, y) = (keep(x) >> 8, keep(y) >> 8);
    (root((x * x + y * y) as u64) << 8) as i64
}

/// Heap sort. The sort of the library takes over 1 KB of the small stack.
pub fn order<T, K: Ord>(v: &mut [T], key: impl Fn(&T) -> K) {
    let mut n = v.len();
    let mut top = n / 2;
    while n > 1 {
        if top > 0 {
            top -= 1;
        } else {
            n -= 1;
            v.swap(0, n);
        }
        let mut i = top;
        while i * 2 + 1 < n {
            let mut c = i * 2 + 1;
            if c + 1 < n && key(&v[c]) < key(&v[c + 1]) {
                c += 1;
            }
            if key(&v[i]) >= key(&v[c]) {
                break;
            }
            v.swap(i, c);
            i = c;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn numbers_names_and_strings() {
        assert_eq!(fixed(b"-12.5"), Some(-(12 * ONE + ONE / 2)));
        assert_eq!(fixed(b"--.25"), Some(-ONE / 4));
        assert_eq!(fixed(b"0.00-35"), Some(0));
        assert_eq!(fixed(b"4."), Some(4 * ONE));
        assert_eq!(fixed(b"99999999999999"), Some(1 << 46));
        for bad in [b"".as_slice(), b"-", b"abc", b"/3"] {
            assert_eq!(fixed(bad), None);
        }
        assert!(same(b"/F#20x", b"/F x") && same(b"/A#42", b"/AB") && !same(b"/A", b"/AB"));
        let all = |s: &[u8]| bytes(s).collect::<Vec<u8>>();
        assert_eq!(all(b"(a\\(b\\)\\\n\\101\\7\\n)"), b"a(b)A\x07\n");
        assert_eq!(all(b"<48 65 6>"), b"He\x60");
        assert_eq!(Tokens(b"(a\\)").next(), None);
        assert_eq!(length(3 * ONE, 4 * ONE), 5 * ONE);
        assert_eq!(get(b"<</A#42 5/C>>", b"/AB"), Some(b"5".as_slice()));
        assert_eq!(get(b"<</Length 8 1 R/X[1 0 R]", b"/X"), Some(b"[1 0 R]".as_slice()));
        assert_eq!(reference(b"8 1 R"), Some(8));
        assert_eq!(get(b"<</C>>", b"/C"), None);
    }

    #[test]
    fn sorted() {
        let mut seed = 3u32;
        for n in 0..200 {
            let mut v = [0u32; 200];
            for v in &mut v[..n] {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                *v = seed >> 25;
            }
            let mut want = v;
            want[..n].sort();
            order(&mut v[..n], |v| *v);
            assert_eq!(v, want);
        }
    }
}
