//! The parser from `cJSON.c`.
//!
//! `Parser` pairs the C `parse_buffer` with its input as a slice, so byte access is
//! bounds-checked. `buffer.offset` is the position in the input, as in C.

use std::mem::MaybeUninit;
use std::{ptr, slice};

use libc::{c_char, c_int, c_uchar, c_uint, size_t};

use crate::cjson::cJSON_Delete;
use crate::internal::*;
use crate::types::*;

pub struct Parser<'a> {
    buffer: &'a mut parse_buffer,
    input: &'a [c_uchar],
}

/// The children of an array or object while it is being parsed.
struct ItemList {
    head: *mut cJSON,
    tail: *mut cJSON,
}

impl ItemList {
    fn new() -> Self {
        ItemList {
            head: ptr::null_mut(),
            tail: ptr::null_mut(),
        }
    }

    /// Appends a new, zeroed item. None if allocation fails.
    fn push_new(&mut self, hooks: &internal_hooks) -> Option<&mut cJSON> {
        // SAFETY: the hooks are valid.
        let new_item = unsafe { cJSON_New_Item(hooks) };
        // SAFETY: NULL or a new item that nothing else points to.
        let node = unsafe { new_item.as_mut() }?;

        if self.head.is_null() {
            self.head = new_item;
        } else {
            // SAFETY: a list with a head has a valid tail, which the list owns.
            unsafe { (*self.tail).next = new_item };
            node.prev = self.tail;
        }
        self.tail = new_item;

        Some(node)
    }

    /// Hands over the finished list. The head's `prev` points to the last item.
    fn finish(self) -> *mut cJSON {
        // SAFETY: NULL or an item the list owns.
        if let Some(head) = unsafe { self.head.as_mut() } {
            head.prev = self.tail;
        }

        self.head
    }

    fn delete(self) {
        // SAFETY: NULL or a chain of items the list owns.
        unsafe { cJSON_Delete(self.head) };
    }
}

/// Allocates `length` uninitialised bytes. None if allocation fails.
fn allocate_bytes<'a>(
    hooks: &internal_hooks,
    length: size_t,
) -> Option<&'a mut [MaybeUninit<c_uchar>]> {
    let block = hooks.alloc(length).cast::<MaybeUninit<c_uchar>>();
    if block.is_null() {
        return None;
    }

    // SAFETY: a new block of `length` bytes that nothing else points to.
    Some(unsafe { slice::from_raw_parts_mut(block, length) })
}

/// Parses up to 4 hexadecimal digits. An invalid digit makes the result 0 and ends reading.
pub fn hex4(digits: impl Iterator<Item = c_uchar>) -> c_uint {
    let mut h = 0;
    for digit in digits.take(4) {
        let value = match digit {
            b'0'..=b'9' => digit - b'0',
            b'A'..=b'F' => digit - b'A' + 10,
            b'a'..=b'f' => digit - b'a' + 10,
            _ => return 0,
        };
        h = (h << 4) | c_uint::from(value);
    }

    h
}

/// Converts a UTF-16 literal, one or two sequences of the form \uXXXX, at the start of `input`.
/// Returns the character and the length of the literal.
fn utf16_literal_to_utf8(input: &[c_uchar]) -> Option<(char, usize)> {
    let first_sequence = input.get(..6)?;
    let first_code = hex4(first_sequence[2..].iter().copied());

    match first_code {
        // second half of a surrogate pair without the first
        0xDC00..=0xDFFF => None,
        // UTF16 surrogate pair
        0xD800..=0xDBFF => {
            let second_sequence = input.get(6..12)?;
            if !second_sequence.starts_with(b"\\u") {
                return None;
            }
            let second_code = hex4(second_sequence[2..].iter().copied());
            if !(0xDC00..=0xDFFF).contains(&second_code) {
                return None;
            }
            let codepoint = 0x10000 + (((first_code & 0x3FF) << 10) | (second_code & 0x3FF));
            Some((char::from_u32(codepoint)?, 12))
        }
        _ => Some((char::from_u32(first_code)?, 6)),
    }
}

/// Copies the string literal `input[*position..end]` to `output`, resolving escape sequences,
/// and terminates it. On failure `position` is left at the offending escape sequence.
fn unescape(
    input: &[c_uchar],
    position: &mut usize,
    end: usize,
    output: &mut [MaybeUninit<c_uchar>],
) -> bool {
    let mut length = 0;
    let mut push = |byte: c_uchar| {
        output[length].write(byte);
        length += 1;
    };

    while *position < end {
        let byte = input[*position];
        if byte != b'\\' {
            push(byte);
            *position += 1;
            continue;
        }

        // This can be the closing quote at `end`: a \u with invalid digits skips 6 bytes
        // whatever they are, so it can split a later escape sequence.
        let unescaped = match input[*position + 1] {
            b'b' => b'\x08',
            b'f' => b'\x0C',
            b'n' => b'\n',
            b'r' => b'\r',
            b't' => b'\t',
            escaped @ (b'"' | b'\\' | b'/') => escaped,
            b'u' => {
                let Some((character, sequence_length)) =
                    utf16_literal_to_utf8(&input[*position..end])
                else {
                    return false;
                };
                for &byte in character.encode_utf8(&mut [0; 4]).as_bytes() {
                    push(byte);
                }
                *position += sequence_length;
                continue;
            }
            _ => return false,
        };
        push(unescaped);
        *position += 2;
    }
    push(b'\0');

    true
}

impl<'a> Parser<'a> {
    /// None if the buffer or its content is NULL.
    ///
    /// # Safety
    /// `buffer` must be NULL or valid, and its content readable for `length` bytes, or at least
    /// up to the byte where parsing stops.
    pub unsafe fn new(buffer: *mut parse_buffer) -> Option<Self> {
        // SAFETY: guaranteed by the caller.
        let buffer = unsafe { buffer.as_mut() }?;
        if buffer.content.is_null() {
            return None;
        }
        // C takes any length, a slice at most isize::MAX.
        let length = buffer.length.min(isize::MAX as size_t);
        // SAFETY: guaranteed by the caller.
        let input = unsafe { slice::from_raw_parts(buffer.content, length) };

        Some(Parser { buffer, input })
    }

    /// The byte `index` bytes after the current offset, if it is inside the input.
    fn byte_at(&self, index: usize) -> Option<c_uchar> {
        self.input.get(self.buffer.offset + index).copied()
    }

    /// Everything from the current offset on.
    fn rest(&self) -> &'a [c_uchar] {
        self.input.get(self.buffer.offset..).unwrap_or_default()
    }

    /// Skips whitespace, which here is every byte up to 32, NUL included. When only whitespace
    /// is left the offset ends on the last byte, not after it.
    pub fn skip_whitespace(&mut self) {
        if self.byte_at(0).is_none() {
            return;
        }

        while self.byte_at(0).is_some_and(|byte| byte <= 32) {
            self.buffer.offset += 1;
        }

        if self.buffer.offset == self.buffer.length {
            self.buffer.offset -= 1;
        }
    }

    /// Skips the UTF-8 BOM. False if the parser is not at the beginning of the input.
    pub fn skip_utf8_bom(&mut self) -> bool {
        if self.buffer.offset != 0 {
            return false;
        }

        if self.byte_at(4).is_some() && self.rest().starts_with(b"\xEF\xBB\xBF") {
            self.buffer.offset += 3;
        }

        true
    }

    /// Parses a whole document into `item`.
    pub fn document(&mut self, item: &mut cJSON, require_null_terminated: bool) -> bool {
        self.skip_utf8_bom();
        self.skip_whitespace();
        if !self.value(item) {
            return false;
        }

        // if we require null-terminated JSON without appended garbage, skip and then check for a null terminator
        if require_null_terminated {
            self.skip_whitespace();
            return self.byte_at(0) == Some(b'\0');
        }

        true
    }

    pub fn value(&mut self, item: &mut cJSON) -> bool {
        let rest = self.rest();
        if rest.starts_with(b"null") {
            item.type_ = cJSON_NULL;
            self.buffer.offset += 4;
            return true;
        }
        if rest.starts_with(b"false") {
            item.type_ = cJSON_False;
            self.buffer.offset += 5;
            return true;
        }
        if rest.starts_with(b"true") {
            item.type_ = cJSON_True;
            item.valueint = 1;
            self.buffer.offset += 4;
            return true;
        }

        match self.byte_at(0) {
            Some(b'"') => self.string(item),
            Some(b'-' | b'0'..=b'9') => self.number(item),
            Some(b'[') => self.array(item),
            Some(b'{') => self.object(item),
            _ => false,
        }
    }

    pub fn number(&mut self, item: &mut cJSON) -> bool {
        let decimal_point = get_decimal_point();
        let rest = self.rest();
        let length = rest
            .iter()
            .take_while(|byte| matches!(byte, b'0'..=b'9' | b'+' | b'-' | b'e' | b'E' | b'.'))
            .count();

        // strtod needs a terminated copy that uses the decimal point of the current locale
        let Some(copy) = allocate_bytes(&self.buffer.hooks, length + 1) else {
            return false;
        };
        for (target, &byte) in copy.iter_mut().zip(&rest[..length]) {
            target.write(if byte == b'.' { decimal_point } else { byte });
        }
        copy[length].write(b'\0');

        let start = copy.as_mut_ptr().cast::<c_char>();
        let mut after_end = ptr::null_mut();
        // SAFETY: `start` is a terminated string.
        let number = unsafe { libc::strtod(start, &mut after_end) };
        let parsed = after_end as usize - start as usize;
        // SAFETY: allocated above and not used after this.
        unsafe { self.buffer.hooks.dealloc(start.cast()) };
        if parsed == 0 {
            return false;
        }

        item.valuedouble = number;
        item.valueint = saturate_to_int(number);
        item.type_ = cJSON_Number;
        self.buffer.offset += parsed;

        true
    }

    /// Finds the closing quote of the string at the current offset. Returns its position and the
    /// number of escape sequences before it.
    fn find_string_end(&self) -> Option<(usize, usize)> {
        if self.byte_at(0) != Some(b'"') {
            return None;
        }

        let mut end = self.buffer.offset + 1;
        let mut skipped_bytes = 0;
        loop {
            match self.input.get(end)? {
                b'"' => return Some((end, skipped_bytes)),
                b'\\' => {
                    // the input must not end with a backslash
                    self.input.get(end + 1)?;
                    skipped_bytes += 1;
                    end += 2;
                }
                _ => end += 1,
            }
        }
    }

    pub fn string(&mut self, item: &mut cJSON) -> bool {
        // On failure the offset moves here, even if there was no opening quote.
        let mut position = self.buffer.offset + 1;

        let Some((end, skipped_bytes)) = self.find_string_end() else {
            self.buffer.offset = position;
            return false;
        };
        // This is at most how much we need for the output
        let allocation_length = end - self.buffer.offset - skipped_bytes;
        let Some(output) = allocate_bytes(&self.buffer.hooks, allocation_length + 1) else {
            self.buffer.offset = position;
            return false;
        };
        let unescaped = unescape(self.input, &mut position, end, output);
        let output = output.as_mut_ptr().cast::<c_char>();
        if !unescaped {
            // SAFETY: allocated above and not used after this.
            unsafe { self.buffer.hooks.dealloc(output.cast()) };
            self.buffer.offset = position;
            return false;
        }

        item.type_ = cJSON_String;
        item.valuestring = output;
        self.buffer.offset = end + 1;

        true
    }

    pub fn array(&mut self, item: &mut cJSON) -> bool {
        self.container(item, cJSON_Array, Self::array_items)
    }

    pub fn object(&mut self, item: &mut cJSON) -> bool {
        self.container(item, cJSON_Object, Self::object_items)
    }

    /// What arrays and objects have in common: the nesting limit and what happens to the items.
    /// `parse_items` stops on the closing bracket.
    fn container(
        &mut self,
        item: &mut cJSON,
        type_: c_int,
        parse_items: fn(&mut Self, &mut ItemList) -> bool,
    ) -> bool {
        if self.buffer.depth >= CJSON_NESTING_LIMIT {
            return false; // too deeply nested
        }
        self.buffer.depth += 1;

        let mut items = ItemList::new();
        if !parse_items(self, &mut items) {
            // As in C, the depth is not restored.
            items.delete();
            return false;
        }

        self.buffer.depth -= 1;
        item.type_ = type_;
        item.child = items.finish();
        self.buffer.offset += 1;

        true
    }

    /// Skips the opening bracket and the whitespace after it. None if the input ends there,
    /// otherwise whether the container is empty. If it is not, the offset is left on the byte
    /// in front of the first element.
    fn open_container(&mut self, close: c_uchar) -> Option<bool> {
        self.buffer.offset += 1;
        self.skip_whitespace();
        let next = self.byte_at(0);
        if next == Some(close) {
            return Some(true);
        }
        self.buffer.offset -= 1;

        next.map(|_| false)
    }

    fn array_items(&mut self, items: &mut ItemList) -> bool {
        if self.byte_at(0) != Some(b'[') {
            return false; // not an array
        }
        match self.open_container(b']') {
            None => return false,
            Some(true) => return true,
            Some(false) => {}
        }

        loop {
            let Some(item) = items.push_new(&self.buffer.hooks) else {
                return false;
            };

            self.buffer.offset += 1;
            self.skip_whitespace();
            if !self.value(item) {
                return false;
            }
            self.skip_whitespace();

            if self.byte_at(0) != Some(b',') {
                return self.byte_at(0) == Some(b']');
            }
        }
    }

    fn object_items(&mut self, items: &mut ItemList) -> bool {
        if self.byte_at(0) != Some(b'{') {
            return false; // not an object
        }
        match self.open_container(b'}') {
            None => return false,
            Some(true) => return true,
            Some(false) => {}
        }

        loop {
            let Some(item) = items.push_new(&self.buffer.hooks) else {
                return false;
            };

            if self.byte_at(1).is_none() {
                return false; // nothing comes after the comma
            }

            // parse the name of the child
            self.buffer.offset += 1;
            self.skip_whitespace();
            if !self.string(item) {
                return false;
            }
            self.skip_whitespace();
            item.string = std::mem::replace(&mut item.valuestring, ptr::null_mut());

            if self.byte_at(0) != Some(b':') {
                return false;
            }

            // parse the value
            self.buffer.offset += 1;
            self.skip_whitespace();
            if !self.value(item) {
                return false;
            }
            self.skip_whitespace();

            if self.byte_at(0) != Some(b',') {
                return self.byte_at(0) == Some(b'}');
            }
        }
    }
}
