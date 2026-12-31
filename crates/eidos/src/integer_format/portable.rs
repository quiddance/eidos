use icu_decimal::{input::Decimal, DecimalFormatter};
use icu_locale_core::Locale;

pub(super) struct Formatter(DecimalFormatter);

impl Formatter {
    pub(super) fn new(locale: Locale) -> Result<Self, String> {
        DecimalFormatter::try_new(locale.into(), Default::default())
            .map(Self)
            .map_err(|error| error.to_string())
    }

    pub(super) fn format(&self, value: i64) -> String {
        self.0.format(&Decimal::from(value)).to_string()
    }
}

#[cfg(test)]
mod tests {
    use super::Formatter;

    #[test]
    fn indian_grouping_uses_pairs_after_the_first_three_digits() {
        let formatter = Formatter::new("en-IN".parse().unwrap()).unwrap();
        assert_eq!(formatter.format(12_345_678), "1,23,45,678");
    }

    #[test]
    fn arabic_digits_and_grouping_follow_the_numbering_system() {
        let arabic = Formatter::new("ar-EG".parse().unwrap()).unwrap();
        let latin = Formatter::new("ar-EG-u-nu-latn".parse().unwrap()).unwrap();
        assert_eq!(arabic.format(1_234), "١٬٢٣٤");
        assert_eq!(latin.format(1_234), "1,234");
    }
}
