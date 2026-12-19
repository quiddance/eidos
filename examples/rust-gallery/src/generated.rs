pub fn design_tokens() -> eidos::DesignTokens {
    let mut tokens = eidos::DesignTokens::new();
    tokens.set("palette/indigo", eidos::Color(0x3b3bb5ff));
    tokens.alias("emphasis", "palette/indigo");
    tokens.set("space/compact", 10.0_f32);
    tokens.alias("gap/actions", "space/compact");
    tokens.set("gap/content", 16.0_f32);
    tokens.set("palette/mist", eidos::Color(0xeef0ffff));
    tokens.set("radius/card", 16.0_f32);
    tokens.set("radius/control", 9.0_f32);
    tokens.set("radius/pill", 32.0_f32);
    tokens.set("radius/small", 4.0_f32);
    tokens.set("size/avatar", 64.0_f32);
    tokens.set("size/control", 40.0_f32);
    tokens.set("size/icon", 20.0_f32);
    tokens.set("size/marker", 10.0_f32);
    tokens.set("space/medium", 16.0_f32);
    tokens.alias("space/inset", "space/medium");
    tokens.set("space/large", 32.0_f32);
    tokens.set("space/small", 8.0_f32);
    tokens.alias("surface", "palette/mist");
    tokens.set("title/family", "Helvetica");
    tokens.set("title/size", 22.0_f32);
    tokens.set("title/weight", 700.0_f32);
    tokens
}
