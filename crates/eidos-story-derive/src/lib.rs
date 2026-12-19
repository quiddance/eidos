use proc_macro::TokenStream;
use quote::quote;
use syn::{parse_macro_input, Data, DeriveInput, Expr, Fields, LitStr, Path};

#[proc_macro_derive(StoryProps, attributes(story))]
pub fn derive(input: TokenStream) -> TokenStream {
    expand(parse_macro_input!(input as DeriveInput))
        .unwrap_or_else(|e| e.into_compile_error().into())
}

fn expand(input: DeriveInput) -> syn::Result<TokenStream> {
    let name = input.ident;
    let fields = match input.data {
        Data::Struct(s) => match s.fields {
            Fields::Named(fields) => fields.named,
            _ => {
                return Err(syn::Error::new_spanned(
                    name,
                    "StoryProps requires named fields",
                ))
            }
        },
        _ => {
            return Err(syn::Error::new_spanned(
                name,
                "StoryProps requires a struct",
            ))
        }
    };
    let mut bindings = Vec::new();
    let mut controls = Vec::new();
    for field in fields {
        let ident = field.ident.unwrap();
        let mut label = None;
        let mut skip = false;
        let mut custom = None;
        let mut options = Vec::new();
        for attr in field.attrs.iter().filter(|a| a.path().is_ident("story")) {
            attr.parse_nested_meta(|meta| {
                if meta.path.is_ident("skip") {
                    skip = true;
                } else if meta.path.is_ident("label") {
                    label = Some(meta.value()?.parse::<LitStr>()?);
                } else if meta.path.is_ident("with") {
                    custom = Some(meta.value()?.parse::<Path>()?);
                } else if ["min", "max", "step"]
                    .iter()
                    .any(|key| meta.path.is_ident(key))
                {
                    let value = meta.value()?.parse::<Expr>()?;
                    let key = meta.path;
                    options.push(quote!(#key: ::core::option::Option::Some((#value) as f64)));
                } else {
                    return Err(meta.error("expected label, min, max, step, skip or with"));
                }
                Ok(())
            })?;
        }
        if skip {
            if label.is_some() || custom.is_some() || !options.is_empty() {
                return Err(syn::Error::new_spanned(
                    ident,
                    "skip cannot be combined with other story options",
                ));
            }
            continue;
        }
        let label = label.unwrap_or_else(|| {
            let mut text = ident
                .to_string()
                .trim_start_matches("r#")
                .split('_')
                .filter(|s| !s.is_empty())
                .collect::<Vec<_>>()
                .join(" ");
            if let Some(first) = text.get_mut(..1) {
                first.make_ascii_uppercase();
            }
            LitStr::new(&text, ident.span())
        });
        controls.push(if let Some(path) = custom {
            if !options.is_empty() {
                return Err(syn::Error::new_spanned(
                    ident,
                    "custom controls define their own range",
                ));
            }
            quote!(#path(ui, #label, &self.#ident);)
        } else {
            let defaults =
                (options.len() < 3).then(|| quote!(..::core::default::Default::default()));
            bindings.push(quote!(::eidos_story::props::StoryControl::bind_reload(&self.#ident, stringify!(#ident), fields,
                ::eidos_story::props::Range { #(#options,)* #defaults });));
            quote!(::eidos_story::props::StoryControl::control(&self.#ident, ui, #label,
                ::eidos_story::props::Range { #(#options,)* #defaults });)
        });
    }
    let (implementation, ty, clause) = input.generics.split_for_impl();
    Ok(quote! {
        impl #implementation ::eidos_story::StoryProps for #name #ty #clause {
            ::eidos_story::__story_reload! {
              fn bind_reload(&self, fields: &mut ::eidos_story::props::Fields) {
                #(#bindings)*
              }
            }
            fn controls(&self, ui: &mut ::eidos_story::props::Ui) {
                #(#controls)*
            }
        }
    }
    .into())
}
