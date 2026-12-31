use core_foundation::{base::TCFType, string::CFString};
use core_foundation_sys::{
    base::{kCFAllocatorDefault, CFRelease},
    locale::{CFLocaleCopyCurrent, CFLocaleCreate},
    number::kCFNumberSInt64Type,
    number_formatter::{
        kCFNumberFormatterDecimalStyle, CFNumberFormatterCreate,
        CFNumberFormatterCreateStringWithValue, CFNumberFormatterRef,
    },
};

pub(super) struct Formatter(CFNumberFormatterRef);

impl Formatter {
    pub(super) fn new(locale: Option<&str>) -> Result<Self, String> {
        // Both locale constructors return an owned reference. The formatter
        // keeps its own locale, so release ours even if creation fails.
        unsafe {
            let locale = match locale {
                Some(tag) => CFLocaleCreate(
                    kCFAllocatorDefault,
                    CFString::new(tag).as_concrete_TypeRef(),
                ),
                None => CFLocaleCopyCurrent(),
            };
            if locale.is_null() {
                return Err("Could not create the number locale".into());
            }
            let formatter = CFNumberFormatterCreate(
                kCFAllocatorDefault,
                locale,
                kCFNumberFormatterDecimalStyle,
            );
            CFRelease(locale.cast());
            if formatter.is_null() {
                return Err("Could not create the integer formatter".into());
            }
            Ok(Self(formatter))
        }
    }

    pub(super) fn format(&self, value: i64) -> String {
        // CF reads the signed 64-bit value synchronously and returns an owned string.
        unsafe {
            let text = CFNumberFormatterCreateStringWithValue(
                kCFAllocatorDefault,
                self.0,
                kCFNumberSInt64Type,
                std::ptr::from_ref(&value).cast(),
            );
            if text.is_null() {
                return value.to_string();
            }
            CFString::wrap_under_create_rule(text).to_string()
        }
    }
}

impl Drop for Formatter {
    fn drop(&mut self) {
        // This object owns the non-null reference returned by CFNumberFormatterCreate.
        unsafe { CFRelease(self.0.cast()) }
    }
}
