idf_component_register(SRCS "jz_ui.c" "assets/jz_font_ui.c" "assets/jz_font_heading.c"
                            "assets/jz_font_body.c" "assets/jz_font_pairing.c"
                       INCLUDE_DIRS "include"
                       EMBED_FILES "assets/jz_mark.rgb565" "assets/jz_boot_mark.rgb565a8"
                                   "assets/jz_publisher_banner.rgb565" "assets/jz_dedication_scene.rgb565"
                                   "assets/jz_font_body_glyphs.bin")
