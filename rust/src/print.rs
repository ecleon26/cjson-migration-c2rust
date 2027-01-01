//! The printer from `cJSON.c`.
//!
//! `Printer::ensure` hands out the reserved part of the output as a slice, so writes are
//! bounds-checked. Every reservation asks for the same size as in C, which decides when the
//! buffer grows and how much output a failed print leaves behind.

use std::ffi::CStr;
use std::mem::MaybeUninit;
use std::{ptr, slice};

use libc::{c_char, c_double, c_int, c_uchar, size_t};

use crate::internal::*;
use crate::types::*;

pub struct Printer<'a> {
    buffer: &'a mut printbuffer,
}

/// The children of an array or object.
fn children(item: &cJSON) -> impl Iterator<Item = &cJSON> {
    // SAFETY: the links of a valid item are NULL or point to valid items.
    let first = unsafe { item.child.as_ref() };
    // SAFETY: as above.
    std::iter::successors(first, |child| unsafe { child.next.as_ref() })
}

/// The bytes of a string of an item, with the terminator. None if it is NULL.
fn string_bytes(item: &cJSON, string: *const c_char) -> Option<&[c_uchar]> {
    if string.is_null() {
        return None;
    }

    // SAFETY: the strings of a valid item are terminated and live as long as the item.
    Some(unsafe { CStr::from_ptr(string) }.to_bytes_with_nul())
}

/// The character after the backslash, for bytes with a two-character escape sequence.
fn short_escape(byte: c_uchar) -> Option<c_uchar> {
    match byte {
        b'"' | b'\\' => Some(byte),
        b'\x08' => Some(b'b'),
        b'\x0C' => Some(b'f'),
        b'\n' => Some(b'n'),
        b'\r' => Some(b'r'),
        b'\t' => Some(b't'),
        _ => None,
    }
}

/// Copies `bytes` to the start of `output`.
fn copy(output: &mut [MaybeUninit<c_uchar>], bytes: &[c_uchar]) {
    for (target, &byte) in output[..bytes.len()].iter_mut().zip(bytes) {
        target.write(byte);
    }
}

/// Whether two numbers are equal within the precision of a double.
pub fn nearly_equal(a: c_double, b: c_double) -> bool {
    let largest = if a.abs() > b.abs() { a.abs() } else { b.abs() };

    (a - b).abs() <= largest * c_double::EPSILON
}

/// Formats a number with libc. Returns the buffer and the length, which is negative if that
/// failed and can be larger than the buffer.
fn format_number(item: &cJSON) -> ([c_uchar; 64], c_int) {
    let number = item.valuedouble;
    let mut text = [0; 64];
    let start = text.as_mut_ptr().cast::<c_char>();
    let size = text.len();

    let length = if number.is_nan() || number.is_infinite() {
        copy_literal(&mut text, b"null")
    } else if number == c_double::from(item.valueint) {
        // SAFETY: the buffer has `size` bytes and the format matches the argument.
        unsafe { libc::snprintf(start, size, c"%d".as_ptr(), item.valueint) }
    } else {
        // Try 15 decimal places of precision to avoid nonsignificant nonzero digits
        // SAFETY: as above.
        let length = unsafe { libc::snprintf(start, size, c"%1.15g".as_ptr(), number) };

        // Check whether the original double can be recovered
        let mut test: c_double = 0.0;
        // SAFETY: the buffer is terminated and `test` is the double that %lg needs.
        let fields = unsafe { libc::sscanf(start, c"%lg".as_ptr(), &mut test as *mut c_double) };
        if fields == 1 && nearly_equal(test, number) {
            length
        } else {
            // If not, print with 17 decimal places of precision
            // SAFETY: as above.
            unsafe { libc::snprintf(start, size, c"%1.17g".as_ptr(), number) }
        }
    };

    (text, length)
}

fn copy_literal(text: &mut [c_uchar], literal: &[c_uchar]) -> c_int {
    text[..literal.len()].copy_from_slice(literal);

    literal.len() as c_int
}

impl<'a> Printer<'a> {
    /// None if the buffer is NULL.
    ///
    /// # Safety
    /// `buffer` must be NULL or valid, with `buffer.buffer` NULL or writable for `length` bytes
    /// and not overlapping anything that gets printed.
    pub unsafe fn new(buffer: *mut printbuffer) -> Option<Self> {
        // SAFETY: guaranteed by the caller.
        let buffer = unsafe { buffer.as_mut() }?;

        Some(Printer { buffer })
    }

    /// Makes room for at least `needed` more bytes and a terminator. Returns the position of the
    /// current offset, or NULL. If growing the buffer fails, the buffer is freed and set to NULL.
    pub fn reserve(&mut self, needed: size_t) -> *mut c_uchar {
        const LIMIT: size_t = c_int::MAX as size_t;
        let p = &mut *self.buffer;

        if p.buffer.is_null() {
            return ptr::null_mut();
        }
        if p.length > 0 && p.offset >= p.length {
            return ptr::null_mut(); // invalid offset
        }
        if needed > LIMIT {
            return ptr::null_mut(); // sizes bigger than INT_MAX are not supported
        }

        // Unsigned arithmetic wraps in C.
        let needed = needed.wrapping_add(p.offset).wrapping_add(1);
        if needed <= p.length {
            return p.buffer.wrapping_add(p.offset);
        }
        if p.noalloc != 0 {
            return ptr::null_mut();
        }

        // Double the size, or use INT_MAX if that is too much
        let new_size = if needed <= LIMIT / 2 {
            needed * 2
        } else if needed <= LIMIT {
            LIMIT
        } else {
            return ptr::null_mut();
        };

        let old_buffer = p.buffer;
        // SAFETY: the buffer came from these hooks.
        let reallocated = unsafe { p.hooks.realloc(old_buffer.cast(), new_size) };
        let new_buffer: *mut c_uchar = match reallocated {
            Some(block) => block.cast(),
            None => p.hooks.alloc(new_size).cast(),
        };
        if new_buffer.is_null() {
            // SAFETY: still allocated, and cleared so that it is not used after this.
            unsafe { p.hooks.dealloc(old_buffer.cast()) };
            p.length = 0;
            p.buffer = ptr::null_mut();
            return ptr::null_mut();
        }
        if reallocated.is_none() {
            // C copies one byte even if the buffer has none (QUIRKS.md, I2).
            let used = if p.length == 0 && p.offset == 0 {
                0
            } else {
                p.offset.wrapping_add(1)
            };
            // SAFETY: the old buffer has `used` bytes and the new one is larger.
            unsafe { ptr::copy_nonoverlapping(old_buffer, new_buffer, used) };
            // SAFETY: replaced below.
            unsafe { p.hooks.dealloc(old_buffer.cast()) };
        }
        p.length = new_size;
        p.buffer = new_buffer;

        new_buffer.wrapping_add(p.offset)
    }

    /// Like `reserve`, but returns the `needed` bytes as a slice.
    fn ensure(&mut self, needed: size_t) -> Option<&mut [MaybeUninit<c_uchar>]> {
        let output = self.reserve(needed);
        if output.is_null() {
            return None;
        }

        // SAFETY: `reserve` made sure of `needed` bytes, which only the buffer points to.
        Some(unsafe { slice::from_raw_parts_mut(output.cast(), needed) })
    }

    /// Reserves `needed` bytes and writes `bytes` there. Does not move the offset.
    fn write(&mut self, needed: size_t, bytes: &[c_uchar]) -> Option<()> {
        copy(self.ensure(needed)?, bytes);

        Some(())
    }

    /// Moves the offset to the end of the string that was written there.
    fn update_offset(&mut self) {
        if self.buffer.buffer.is_null() {
            return;
        }

        // SAFETY: called after a value or name was printed, which ends with a terminator.
        self.buffer.offset +=
            unsafe { libc::strlen(self.buffer.buffer.add(self.buffer.offset).cast()) };
    }

    fn formatted(&self) -> bool {
        self.buffer.format != 0
    }

    pub fn value(&mut self, item: &cJSON) -> Option<()> {
        match item.type_ & 0xFF {
            cJSON_NULL => self.write(5, b"null\0"),
            cJSON_False => self.write(6, b"false\0"),
            cJSON_True => self.write(5, b"true\0"),
            cJSON_Number => self.number(item),
            cJSON_Raw => {
                let raw = string_bytes(item, item.valuestring)?;
                self.write(raw.len(), raw)
            }
            cJSON_String => self.string(item),
            cJSON_Array => self.array(item),
            cJSON_Object => self.object(item),
            _ => None,
        }
    }

    pub fn number(&mut self, item: &cJSON) -> Option<()> {
        /// What fits in the buffer that C uses, without the terminator.
        const MAX_LENGTH: usize = 25;
        let decimal_point = get_decimal_point();

        let (mut text, length) = format_number(item);
        let length = usize::try_from(length).ok()?;
        if length > MAX_LENGTH {
            return None;
        }

        // replace the decimal point of the current locale with '.'
        for byte in &mut text[..length] {
            if *byte == decimal_point {
                *byte = b'.';
            }
        }
        self.write(length + 1, &text[..=length])?;
        self.buffer.offset += length;

        Some(())
    }

    fn string(&mut self, item: &cJSON) -> Option<()> {
        self.string_ptr(string_bytes(item, item.valuestring))
    }

    /// Prints a string, given with its terminator, as a literal with escape sequences.
    /// None prints an empty string.
    pub fn string_ptr(&mut self, input: Option<&[c_uchar]>) -> Option<()> {
        let Some(input) = input else {
            return self.write(3, b"\"\"\0");
        };
        let input = &input[..input.len() - 1];

        // number of additional characters needed for escaping
        let escape_characters: usize = input
            .iter()
            .map(|&byte| match byte {
                _ if short_escape(byte).is_some() => 1,
                0..=31 => 5, // \uXXXX
                _ => 0,
            })
            .sum();
        let output = self.ensure(input.len() + escape_characters + 3)?;

        let (opening_quote, output) = output.split_at_mut(1);
        copy(opening_quote, b"\"");
        if escape_characters == 0 {
            copy(output, input);
            copy(&mut output[input.len()..], b"\"\0");
            return Some(());
        }

        let mut length = 0;
        let mut push = |bytes: &[c_uchar]| {
            copy(&mut output[length..], bytes);
            length += bytes.len();
        };
        for &byte in input {
            match short_escape(byte) {
                Some(escape) => push(&[b'\\', escape]),
                None if byte < 32 => {
                    let last_digit = b"0123456789abcdef"[usize::from(byte & 0xF)];
                    push(&[b'\\', b'u', b'0', b'0', b'0' + (byte >> 4), last_digit]);
                }
                None => push(&[byte]),
            }
        }
        push(b"\"\0");

        Some(())
    }

    pub fn array(&mut self, item: &cJSON) -> Option<()> {
        self.write(1, b"[")?;
        self.buffer.offset += 1;
        self.buffer.depth += 1;

        for element in children(item) {
            self.value(element)?;
            self.update_offset();
            if !element.next.is_null() {
                let separator: &[c_uchar] = if self.formatted() { b", \0" } else { b",\0" };
                self.write(separator.len(), separator)?;
                self.buffer.offset += separator.len() - 1;
            }
        }

        self.write(2, b"]\0")?;
        self.buffer.depth -= 1;

        Some(())
    }

    pub fn object(&mut self, item: &cJSON) -> Option<()> {
        let opening: &[c_uchar] = if self.formatted() { b"{\n" } else { b"{" };
        self.write(opening.len() + 1, opening)?;
        self.buffer.depth += 1;
        self.buffer.offset += opening.len();

        for member in children(item) {
            if self.formatted() {
                let depth = self.buffer.depth;
                self.ensure(depth)?.fill(MaybeUninit::new(b'\t'));
                self.buffer.offset += depth;
            }

            // print key
            self.string_ptr(string_bytes(member, member.string))?;
            self.update_offset();

            let colon: &[c_uchar] = if self.formatted() { b":\t" } else { b":" };
            self.write(colon.len(), colon)?;
            self.buffer.offset += colon.len();

            // print value
            self.value(member)?;
            self.update_offset();

            // print comma if not last
            let separator: &[c_uchar] = match (member.next.is_null(), self.formatted()) {
                (false, true) => b",\n\0",
                (false, false) => b",\0",
                (true, true) => b"\n\0",
                (true, false) => b"\0",
            };
            self.write(separator.len(), separator)?;
            self.buffer.offset += separator.len() - 1;
        }

        let indent = if self.formatted() {
            self.buffer.depth - 1
        } else {
            0
        };
        let (tabs, end) = self.ensure(indent + 2)?.split_at_mut(indent);
        tabs.fill(MaybeUninit::new(b'\t'));
        copy(end, b"}\0");
        self.buffer.depth -= 1;

        Some(())
    }
}

/// Prints an item to a new block of exactly the size of the text. NULL on failure.
pub fn print(item: Option<&cJSON>, format: cJSON_bool, hooks: &internal_hooks) -> *mut c_char {
    const DEFAULT_BUFFER_SIZE: size_t = 256;

    let mut buffer = printbuffer {
        buffer: hooks.alloc(DEFAULT_BUFFER_SIZE).cast(),
        length: DEFAULT_BUFFER_SIZE,
        offset: 0,
        depth: 0,
        noalloc: 0,
        format,
        hooks: *hooks,
    };
    if buffer.buffer.is_null() {
        return ptr::null_mut();
    }

    let printed = print_to_end(item, &mut buffer).and_then(|()| shrink(&buffer, hooks));
    if printed.is_none() && !buffer.buffer.is_null() {
        // SAFETY: still allocated, as neither step above succeeded in replacing it.
        unsafe { hooks.dealloc(buffer.buffer.cast()) };
    }

    printed.unwrap_or(ptr::null_mut())
}

fn print_to_end(item: Option<&cJSON>, buffer: &mut printbuffer) -> Option<()> {
    let mut printer = Printer { buffer };
    printer.value(item?)?;
    printer.update_offset();

    Some(())
}

/// Moves the finished text to a block of its exact size. On failure the buffer stays allocated.
fn shrink(buffer: &printbuffer, hooks: &internal_hooks) -> Option<*mut c_char> {
    let size = buffer.offset + 1;

    // SAFETY: the buffer came from these hooks, and is not used again if this succeeds.
    if let Some(printed) = unsafe { hooks.realloc(buffer.buffer.cast(), size) } {
        return (!printed.is_null()).then_some(printed.cast());
    }

    // otherwise copy the JSON over to a new buffer
    let printed = hooks.alloc(size).cast::<c_uchar>();
    if printed.is_null() {
        return None;
    }
    // SAFETY: both blocks have `size` bytes, as the text and its terminator fit in the buffer.
    unsafe { ptr::copy_nonoverlapping(buffer.buffer, printed, size) };
    // SAFETY: not used after this.
    unsafe { hooks.dealloc(buffer.buffer.cast()) };

    Some(printed.cast())
}
