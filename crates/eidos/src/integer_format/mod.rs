#[cfg(target_vendor = "apple")]
mod apple;
#[cfg(not(target_vendor = "apple"))]
mod portable;
#[cfg(target_vendor = "apple")]
use apple::Formatter;
#[cfg(not(target_vendor = "apple"))]
use portable::Formatter;

/// A reusable locale snapshot for displaying integer counts.
///
/// Construct a new formatter when the formatting locale changes. Use the
/// returned text in labels and accessibility names. Keep editor values numeric.
pub struct IntegerFormatter(Formatter);

impl IntegerFormatter {
    /// Use a Unicode locale identifier such as `en-US` or `de-DE`.
    ///
    /// ```
    /// use eidos::IntegerFormatter;
    /// let numbers = IntegerFormatter::new("en-US").unwrap();
    /// assert_eq!(numbers.format(123_456_789), "123,456,789");
    /// ```
    pub fn new(locale: &str) -> Result<Self, String> {
        let tag = locale
            .replace('_', "-")
            .parse::<icu_locale_core::Locale>()
            .map_err(|_| "Invalid formatting locale".to_string())?;
        #[cfg(target_vendor = "apple")]
        let formatter = Formatter::new(Some(&tag.to_string()))?;
        #[cfg(not(target_vendor = "apple"))]
        let formatter = Formatter::new(tag)?;
        Ok(Self(formatter))
    }

    /// Capture the current Apple formatting locale or the system's preferred
    /// locale on other hosts. Pass an explicit locale for app-specific settings.
    pub fn current() -> Result<Self, String> {
        #[cfg(target_vendor = "apple")]
        {
            Formatter::new(None).map(Self)
        }
        #[cfg(not(target_vendor = "apple"))]
        {
            Self::new(&sys_locale::get_locale().ok_or("No system locale available")?)
        }
    }

    /// Format a signed integer without converting it to floating point.
    pub fn format(&self, value: i64) -> String {
        self.0.format(value)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn grouping_keeps_the_full_signed_range() {
        let numbers = IntegerFormatter::new("en_US").unwrap();
        for (value, expected) in [
            (0, "0"),
            (999, "999"),
            (1_000, "1,000"),
            (987_654_321, "987,654,321"),
            (i64::MAX, "9,223,372,036,854,775,807"),
            (i64::MIN, "-9,223,372,036,854,775,808"),
        ] {
            assert_eq!(numbers.format(value), expected);
        }
    }

    #[cfg(target_vendor = "apple")]
    #[test]
    fn current_locale_can_format_counts() {
        let formatter = IntegerFormatter::current().unwrap();
        assert!(!formatter.format(123_456_789).is_empty());
    }

    #[test]
    fn independent_locales_and_invalid_input() {
        let german = IntegerFormatter::new("de-DE").unwrap();
        let english = IntegerFormatter::new("en-US").unwrap();
        assert_eq!(german.format(123_456), "123.456");
        assert_eq!(english.format(123_456), "123,456");
        assert_eq!(german.format(-123_456), "-123.456");
        for tag in ["", "en--US", "en-US\0", "not a locale"] {
            assert!(IntegerFormatter::new(tag).is_err());
        }
    }
}
