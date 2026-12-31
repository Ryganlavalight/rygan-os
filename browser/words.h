// The names that the browser knows by heart: of tags, attributes, styles and their values. A _ stands for a -.
#define WORDS(X) \
    X(a) X(abbr) X(acronym) X(address) X(annotation_xml) X(applet) X(area) X(article) X(aside) X(audio) X(b) X(base) X(basefont) \
    X(bdi) X(bdo) X(bgsound) X(big) X(blockquote) X(body) X(br) X(button) X(canvas) X(caption) X(center) X(circle) X(cite) \
    X(clippath) X(code) X(col) X(colgroup) X(data) X(datalist) X(dd) X(defs) X(del) X(desc) X(details) X(dfn) X(dialog) X(dir) \
    X(div) X(dl) X(dt) X(ellipse) X(em) X(embed) X(fieldset) X(figcaption) X(figure) X(filter) X(font) X(footer) X(foreignobject) \
    X(form) X(frame) X(frameset) X(g) X(h1) X(h2) X(h3) X(h4) X(h5) X(h6) X(head) X(header) X(hgroup) X(hr) X(html) X(i) \
    X(iframe) X(image) X(img) X(input) X(ins) X(isindex) X(kbd) X(keygen) X(label) X(legend) X(li) X(line) X(lineargradient) \
    X(link) X(listing) X(main) X(malignmark) X(map) X(mark) X(marker) X(marquee) X(mask) X(math) X(menu) X(menuitem) X(meta) \
    X(meter) X(mglyph) X(mi) X(mn) X(mo) X(ms) X(mtext) X(nav) X(nobr) X(noembed) X(noframes) X(noscript) X(object) X(ol) \
    X(optgroup) X(option) X(output) X(p) X(param) X(path) X(pattern) X(picture) X(plaintext) X(polygon) X(polyline) X(pre) \
    X(progress) X(q) X(radialgradient) X(rb) X(rect) X(rp) X(rt) X(rtc) X(ruby) X(s) X(samp) X(script) X(search) X(section) \
    X(select) X(slot) X(small) X(source) X(span) X(stop) X(strike) X(strong) X(style) X(sub) X(summary) X(sup) X(svg) X(switch) \
    X(symbol) X(table) X(tbody) X(td) X(template) X(text) X(textarea) X(tfoot) X(th) X(thead) X(time) X(title) X(tr) X(track) \
    X(tspan) X(tt) X(u) X(ul) X(use) X(var) X(video) X(wbr) X(xmp) \
    /* attributes */ \
    X(MOVED) X(STATES) X(SPACE) X(action) X(async) X(autofocus) X(defer) X(language) X(nomodule) X(sandbox) X(enctype) X(formaction) X(formenctype) X(formmethod) X(tabindex) X(align) X(alink) X(alt) X(background) X(bgcolor) X(border) X(cellpadding) X(cellspacing) X(charset) X(checked) \
    X(class) X(clear) X(color) X(cols) X(colspan) X(content) X(controls) X(cx) X(cy) X(d) X(data_src) X(data_srcset) \
    X(definitionurl) X(disabled) X(dx) X(dy) X(encoding) X(face) X(for) X(fx) X(fy) X(gradienttransform) X(gradientunits) \
    X(height) X(hidden) X(href) X(hspace) X(http_equiv) X(id) X(lang) X(loading) X(maxlength) X(media) X(method) X(multiple) X(name) \
    X(noshade) X(nowrap) X(offset) X(open) X(patterntransform) X(patternunits) X(placeholder) X(points) X(poster) \
    X(preserveaspectratio) X(r) X(readonly) X(rel) X(required) X(reversed) X(rows) X(rowspan) X(rules) X(rx) X(ry) X(selected) \
    X(size) X(sizes) X(spreadmethod) X(src) X(srcset) X(start) X(target) X(type) X(valign) X(value) X(viewbox) X(vlink) X(vspace) \
    X(width) X(x) X(x1) X(x2) X(xmlns) X(y) X(y1) X(y2) \
    /* styles */ \
    X(accent_color) X(align_content) X(align_items) X(align_self) X(all) X(animation) X(animation_fill_mode) X(animation_name) \
    X(appearance) X(aspect_ratio) X(background_attachment) X(background_clip) X(background_color) X(background_image) \
    X(background_origin) X(background_position) X(background_position_x) X(background_position_y) X(background_repeat) \
    X(background_size) X(block_size) X(border_block) X(border_block_color) X(border_block_end) X(border_block_end_color) \
    X(border_block_end_style) X(border_block_end_width) X(border_block_start) X(border_block_start_color) \
    X(border_block_start_style) X(border_block_start_width) X(border_block_style) X(border_block_width) X(border_bottom) \
    X(border_bottom_color) X(border_bottom_left_radius) X(border_bottom_right_radius) X(border_bottom_style) \
    X(border_bottom_width) X(border_collapse) X(border_color) X(border_end_end_radius) X(border_end_start_radius) \
    X(border_image) X(border_inline) X(border_inline_color) X(border_inline_end) X(border_inline_end_color) \
    X(border_inline_end_style) X(border_inline_end_width) X(border_inline_start) X(border_inline_start_color) \
    X(border_inline_start_style) X(border_inline_start_width) X(border_inline_style) X(border_inline_width) X(border_left) \
    X(border_left_color) X(border_left_style) X(border_left_width) X(border_radius) X(border_right) X(border_right_color) \
    X(border_right_style) X(border_right_width) X(border_spacing) X(border_start_end_radius) X(border_start_start_radius) \
    X(border_style) X(border_top) X(border_top_color) X(border_top_left_radius) X(border_top_right_radius) X(border_top_style) \
    X(border_top_width) X(border_width) X(bottom) X(box_shadow) X(box_sizing) X(break_after) X(break_before) X(break_inside) \
    X(caption_side) X(clip) X(clip_path) X(clip_rule) X(color_scheme) X(column_count) X(column_gap) X(column_rule) \
    X(column_rule_color) X(column_rule_style) X(column_rule_width) X(column_span) X(column_width) X(columns) X(contain) \
    X(contain_intrinsic_size) X(contain_intrinsic_width) X(contain_intrinsic_height) X(contain_intrinsic_inline_size) \
    X(contain_intrinsic_block_size) X(background_blend_mode) X(darken) X(lighten) X(color_dodge) X(color_burn) X(hard_light) X(soft_light) \
    X(difference) X(exclusion) X(saturation) X(luminosity) X(backface_visibility) X(scroll_margin) X(scroll_margin_top) X(scroll_margin_right) X(scroll_margin_bottom) X(scroll_margin_left) X(scroll_margin_block) X(scroll_margin_inline) X(scroll_padding) \
    X(scroll_padding_top) X(scroll_padding_right) X(scroll_padding_bottom) X(scroll_padding_left) X(scroll_padding_block) X(scroll_padding_inline) \
    X(scroll_margin_block_start) X(scroll_margin_block_end) X(scroll_margin_inline_start) X(scroll_margin_inline_end) X(scroll_padding_block_start) \
    X(scroll_padding_block_end) X(scroll_padding_inline_start) X(scroll_padding_inline_end) \
    X(bordercolor) X(transform_style) X(flat) X(preserve_3d) X(container_name) X(container_type) X(content_visibility) X(counter_increment) X(counter_reset) X(counter_set) X(cursor) X(direction) \
    X(display) X(empty_cells) X(fill) X(fill_opacity) X(fill_rule) X(flex) X(flex_basis) X(flex_direction) X(flex_flow) \
    X(flex_grow) X(flex_shrink) X(flex_wrap) X(float) X(font_family) X(font_size) X(font_stretch) X(font_style) X(font_variant) \
    X(font_weight) X(gap) X(grid) X(grid_area) X(grid_auto_columns) X(grid_auto_flow) X(grid_auto_rows) X(grid_column) \
    X(grid_column_end) X(grid_column_gap) X(grid_column_start) X(grid_gap) X(grid_row) X(grid_row_end) X(grid_row_gap) \
    X(grid_row_start) X(grid_template) X(grid_template_areas) X(grid_template_columns) X(grid_template_rows) X(hyphens) \
    X(inline_size) X(inset) X(inset_block) X(inset_block_end) X(inset_block_start) X(inset_inline) X(inset_inline_end) \
    X(inset_inline_start) X(isolation) X(justify_content) X(justify_items) X(justify_self) X(left) X(letter_spacing) \
    X(line_clamp) X(line_height) X(list_style) X(list_style_image) X(list_style_position) X(list_style_type) X(margin) \
    X(margin_block) X(margin_block_end) X(margin_block_start) X(margin_bottom) X(margin_inline) X(margin_inline_end) \
    X(margin_inline_start) X(margin_left) X(margin_right) X(margin_top) X(mask_image) X(mask_position) X(mask_repeat) \
    X(mask_size) X(max_block_size) X(max_height) X(max_inline_size) X(max_width) X(min_block_size) X(min_height) \
    X(min_inline_size) X(min_width) X(mix_blend_mode) X(object_fit) X(object_position) X(opacity) X(order) X(orphans) X(outline) \
    X(outline_color) X(outline_offset) X(outline_style) X(outline_width) X(overflow) X(overflow_wrap) X(overflow_x) X(overflow_y) \
    X(padding) X(padding_block) X(padding_block_end) X(padding_block_start) X(padding_bottom) X(padding_inline) \
    X(padding_inline_end) X(padding_inline_start) X(padding_left) X(padding_right) X(padding_top) X(paint_order) X(place_content) \
    X(place_items) X(place_self) X(pointer_events) X(position) X(quotes) X(resize) X(right) X(rotate) X(row_gap) X(scale) \
    X(stop_color) X(stop_opacity) X(stroke) X(stroke_dasharray) X(stroke_dashoffset) X(stroke_linecap) X(stroke_linejoin) \
    X(stroke_miterlimit) X(stroke_opacity) X(stroke_width) X(tab_size) X(table_layout) X(text_align) X(text_align_last) \
    X(text_anchor) X(text_decoration) X(text_decoration_color) X(text_decoration_line) X(text_decoration_style) \
    X(text_decoration_thickness) X(text_indent) X(text_overflow) X(text_shadow) X(text_transform) X(text_underline_offset) \
    X(text_wrap) X(text_wrap_mode) X(text_wrap_style) X(top) X(transform) X(transform_origin) X(translate) X(unicode_bidi) \
    X(user_select) X(vector_effect) X(vertical_align) X(visibility) X(white_space) X(white_space_collapse) X(widows) \
    X(will_change) X(word_break) X(word_spacing) X(word_wrap) X(writing_mode) X(z_index) X(zoom) \
    /* values */ \
    X(absolute) X(additive) X(alphabetic) X(always) X(anywhere) X(armenian) X(auto) X(auto_fill) X(auto_fit) X(avoid) \
    X(avoid_column) X(backwards) X(balance) X(baseline) X(bevel) X(blink) X(block) X(bold) X(bolder) X(border_box) X(both) \
    X(break_all) X(break_spaces) X(break_word) X(butt) X(capitalize) X(cjk_decimal) X(clone) X(closest_corner) \
    X(closest_side) X(collapse) X(column) X(column_reverse) X(contents) X(content_box) X(cover) X(crosshair) \
    X(currentcolor) X(cursive) X(dashed) X(decimal) X(decimal_leading_zero) X(default) X(dense) X(disc) \
    X(disclosure_closed) X(disclosure_open) X(dotted) X(double) X(e_resize) X(end) X(evenodd) X(expanded) X(extra_condensed) \
    X(fantasy) X(farthest_corner) X(farthest_side) X(fit_content) X(fixed) X(flex_end) X(flex_start) X(flow) X(flow_root) \
    X(forwards) X(from) X(full_width) X(georgian) X(grab) X(groove) X(hide) X(horizontal) X(infinite) \
    X(inherit) X(initial) X(inline) X(inline_block) X(inline_flex) X(inline_grid) X(inline_table) X(inside) X(inter_word) \
    X(invert) X(isolate) X(italic) X(justify) X(large) X(larger) X(last) X(layout) X(legacy) X(lighter) X(line_through) \
    X(linear) X(list_item) X(local) X(lower_alpha) X(lower_greek) X(lower_latin) X(lower_roman) X(lowercase) X(ltr) X(luminance) \
    X(manual) X(match_parent) X(max_content) X(medium) X(middle) X(min_content) X(minimal_ui) X(miter) X(monospace) X(move) \
    X(multiply) X(n_resize) X(no_drop) X(no_repeat) X(none) X(nonzero) X(normal) X(not_allowed) X(objectboundingbox) \
    X(oblique) X(outset) X(outside) X(over) X(overlay) X(overline) X(paint) X(plus_lighter) X(pointer) X(preserve) \
    X(preserve_breaks) X(pretty) X(px) X(reflect) X(relative) X(repeat) X(repeat_x) X(repeat_y) X(revert) X(revert_layer) X(ridge) \
    X(round) X(row) X(row_reverse) X(rtl) X(running) X(safe) X(sans_serif) X(scale_down) X(scroll) X(self_end) X(self_start) \
    X(separate) X(serif) X(sideways) X(slice) X(small_caps) X(smaller) X(solid) X(space_around) X(space_between) \
    X(space_evenly) X(space) X(square) X(static) X(status_bar) X(step) X(sticky) X(stretch) X(subgrid) X(super) X(system_ui) X(table_caption) \
    X(table_cell) X(table_column) X(table_column_group) X(table_footer_group) X(table_header_group) X(table_row) \
    X(table_row_group) X(text_bottom) X(text_top) X(thick) X(thin) X(to) X(transparent) X(ui_monospace) X(ui_rounded) \
    X(ui_sans_serif) X(ui_serif) X(under) X(underline) X(unsafe) X(unset) X(upper_alpha) X(upper_latin) X(upper_roman) \
    X(uppercase) X(userspaceonuse) X(vertical) X(vertical_lr) X(vertical_rl) X(visible) X(w_resize) X(wait) X(wavy) X(wrap) \
    X(wrap_reverse) X(x_large) X(x_small) X(xx_large) X(xx_small) X(xxx_large) X(zoom_in) \
    /* functions */ \
    X(abs) X(attr) X(blur) X(brightness) X(calc) X(_webkit_calc) X(clamp) X(color_mix) X(conic_gradient) X(contrast) X(counter) X(counters) \
    X(cross_fade) X(drop_shadow) X(env) X(grayscale) X(hsl) X(hsla) X(hue_rotate) X(hwb) X(hypot) X(image_set) X(lab) X(lch) \
    X(light_dark) X(linear_gradient) X(matrix) X(matrix3d) X(max) X(min) X(minmax) X(mod) X(oklab) X(oklch) X(perspective) \
    X(pow) X(radial_gradient) X(rem) X(repeating_conic_gradient) X(repeating_linear_gradient) X(repeating_radial_gradient) \
    X(rgb) X(rgba) X(rotate3d) X(rotatex) X(rotatey) X(rotatez) X(saturate) X(scale3d) X(scalex) X(scaley) X(scalez) X(sepia) \
    X(sign) X(sin) X(cos) X(sqrt) X(skew) X(skewx) X(skewy) X(translate3d) X(translatex) X(translatey) X(translatez) X(url) \
    X(_webkit_gradient) X(_webkit_image_set) X(_webkit_linear_gradient) X(_moz_linear_gradient) \
    /* rules, and what selectors and questions about the window ask for */ \
    X(container) X(scroll_state) X(strict) X(document) X(font_face) X(import) X(keyframes) X(_webkit_keyframes) X(layer) X(namespace) X(page) X(property) \
    X(scope) X(starting_style) X(supports) X(active) X(after) X(any_link) X(autofill) X(before) X(empty) X(enabled) X(first_child) \
    X(first_letter) X(first_line) X(first_of_type) X(focus) X(focus_visible) X(focus_within) X(has) X(host) X(hover) X(in_range) \
    X(indeterminate) X(invalid) X(is) X(last_child) X(last_of_type) X(_webkit_any) X(_webkit_any_link) X(not) X(nth_child) \
    X(nth_last_child) X(nth_last_of_type) X(nth_of_type) X(only_child) X(only_of_type) X(optional) X(placeholder_shown) \
    X(popover_open) X(read_only) X(read_write) X(root) X(selection) X(valid) X(visited) X(where) X(_webkit_scrollbar) \
    X(_webkit_input_placeholder) X(_webkit_details_marker) X(_webkit_autofill) X(_moz_placeholder) X(_ms_input_placeholder) \
    X(and) X(or) X(only) X(of) X(even) X(odd) X(screen) X(print) X(speech) X(any_hover) X(any_pointer) X(coarse) X(fine) \
    X(device_width) X(device_height) X(max_device_width) X(min_device_width) X(max_device_height) X(min_device_height) \
    X(orientation) X(landscape) X(portrait) X(prefers_color_scheme) X(prefers_contrast) X(prefers_reduced_motion) \
    X(prefers_reduced_transparency) X(horizontal_viewport_segments) X(vertical_viewport_segments) X(reduce) X(dark) X(light) X(no_preference) X(forced_colors) X(resolution) X(min_resolution) \
    X(max_resolution) X(min_aspect_ratio) X(max_aspect_ratio) X(display_mode) X(browser) X(standalone) X(scripting) X(update) X(fast) \
    X(monochrome) X(min_color) X(color_gamut) X(srgb) X(p3) X(dynamic_range) X(standard) X(color_index) \
    X(_webkit_device_pixel_ratio) X(_webkit_transform_3d) X(device_aspect_ratio) X(selector) \
    X(overflow_block) X(overflow_inline) X(accent) X(in) X(shorter) X(longer) X(increasing) X(decreasing) X(hue) X(xyz) \
    X(display_p3) X(srgb_linear) X(at) X(checkbox) X(radio) X(submit) X(reset) X(email) X(password) X(number) X(tel) \
    X(date) X(range) X(file) X(stylesheet) X(alternate) X(refresh) X(icon) X(viewport) X(description) X(text_html) X(application_xhtml_xml) \
    X(ms_accelerator) X(child) X(_infinity) X(infinity) X(nan) X(e) X(pi) X(scrollbar_width) X(scrollbar_gutter) \
    X(scrollbar_color) X(backdrop_filter) X(backdrop) X(inert) X(perspective_origin) X(transition) X(transition_property) X(transition_duration) X(transition_delay) X(animation_duration) \
    X(animation_delay) X(animation_iteration_count) X(touch_action) X(font_feature_settings) X(caret_color) \
    X(mask_mode) X(mask_composite) X(mask_clip) X(mask_origin) X(font_kerning) X(font_display) X(unicode_range) X(syntax) X(inherits) \
    X(initial_value) X(selectedcontent) X(details_content) X(text_emphasis) X(field_sizing) X(font_smooth) X(text_rendering) \
    X(canvastext) X(linktext) X(visitedtext) X(activetext) X(buttonface) X(buttontext) X(buttonborder) X(field) X(fieldtext) \
    X(highlight) X(highlighttext) X(selecteditem) X(selecteditemtext) X(graytext) X(accentcolor) X(accentcolortext) \
    X(alpha) X(up) X(nearest) X(size_adjust) X(ascent_override) X(descent_override) X(line_gap_override) X(format) X(font_variation_settings) \
    X(font_variant_ligatures) X(font_variant_caps) X(font_variant_numeric) X(common_ligatures) X(no_common_ligatures) \
    X(discretionary_ligatures) X(no_discretionary_ligatures) X(historical_ligatures) X(no_historical_ligatures) X(contextual) \
    X(no_contextual) X(lining_nums) X(oldstyle_nums) X(proportional_nums) X(tabular_nums) X(off) X(on) X(diagonal_fractions) \
    X(stacked_fractions) X(ordinal) X(slashed_zero) X(all_small_caps) X(math_style) X(_webkit_text_fill_color) X(_webkit_box_orient) \
    X(_webkit_box) X(_webkit_inline_box) X(_webkit_fill_available) X(_moz_available) X(_webkit_center) X(_webkit_left) X(_webkit_right) \
    X(_webkit_sticky) X(_webkit_text_decoration) X(_webkit_match_parent) X(_webkit_auto) X(_moz_fit_content) X(_webkit_min_content) \
    X(_webkit_max_content) X(_webkit_fit_content) X(_moz_min_content) X(_moz_max_content) X(_ms_flexbox) X(_ms_grid) \
    /* measures */ \
    X(ex) X(ch) X(vw) X(vh) X(vmin) X(vmax) X(vi) X(vb) X(svw) X(svh) X(lvw) X(lvh) X(dvw) X(dvh) X(cqw) X(cqh) X(cqi) X(cqb) X(cqmin) X(cqmax) \
    X(cm) X(mm) X(pt) X(pc) X(deg) X(rad) X(turn) X(grad) X(dpi) X(dpcm) X(dppx) X(fr) X(lh) X(rlh) X(cap) X(ic) \
    /* and some more */ \
    X(ellipsis) X(show) X(avoid_page) X(inline_axis) X(block_axis) X(keep_all) X(message_box) X(small_caption) \
    X(ultra_condensed) X(condensed) X(first) X(add) X(intersect) X(subtract) X(match_source) X(auto_flow) X(context_fill) \
    X(context_stroke) X(from_font) X(length) X(pre_wrap) X(pre_line) X(stable) X(ease) X(ease_in) X(ease_out) X(ease_in_out) \
    X(paused) X(reverse) X(step_end) X(step_start) X(textfield) X(searchfield) X(menulist) X(menulist_button) \
    X(margin_start) X(margin_end) X(padding_start) X(inline_start) X(inline_end) X(padding_box) X(flow_start) X(flow_end) \
    X(_internal_center) X(_internal_old) X(_webkit_link) X(captiontext) X(infobackground) X(infotext) X(marktext) X(menutext) \
    X(slotted) X(part) X(state) X(exportparts) X(host_context) X(shadowrootmode) X(shadowrootdelegatesfocus) \
    X(defined) X(modal) X(threeddarkshadow) X(threedface) X(threedhighlight) X(threedlightshadow) X(threedshadow) X(window) X(windowtext) X(_webkit_flex) X(_webkit_inline_flex) \
    X(close_quote) X(open_quote) \
    X(patterncontentunits) X(textlength) X(dominant_baseline) X(mask_type) X(clippathunits) X(maskcontentunits) X(requiredextensions) X(low) X(high) X(optimum) \
    X(h) X(l) X(c) X(w) X(z) X(display_p3_linear) X(a98_rgb) X(prophoto_rgb) X(rec2020) X(xyz_d50) X(xyz_d65) X(contrast_color) X(activeborder) X(activecaption) X(appworkspace) X(buttonhighlight) X(buttonshadow) X(inactiveborder) X(inactivecaption) X(inactivecaptiontext) X(scrollbar) X(windowframe) X(false) X(text_decoration_skip_ink) X(line_break) X(loose) X(listbox) X(progress_bar) X(user_valid) X(user_invalid) X(transform_box) X(fill_box) X(stroke_box) X(view_box) X(margin_box) X(no_clip) X(exclude) \
    X(xywh) X(maskunits) X(xor) X(source_over) X(source_in) X(source_out) \
    X(feblend) X(fecolormatrix) X(fecomponenttransfer) X(fecomposite) X(fedisplacementmap) X(fedropshadow) X(feflood) X(fefunca) X(fefuncb) X(fefuncg) \
    X(fefuncr) X(fegaussianblur) X(feimage) X(femerge) X(femergenode) X(femorphology) X(feoffset) X(fetile) X(feturbulence) X(filterunits) X(primitiveunits) \
    X(in2) X(result) X(stddeviation) X(mode) X(operator) X(k1) X(k2) X(k3) X(k4) X(radius) X(tablevalues) X(slope) X(intercept) X(amplitude) X(exponent) \
    X(basefrequency) X(numoctaves) X(seed) X(xchannelselector) X(ychannelselector) X(color_interpolation_filters) X(flood_color) X(flood_opacity) \
    X(values) X(marker_start) X(marker_mid) X(marker_end) X(markerwidth) X(markerheight) X(markerunits) X(refx) X(refy) X(orient) \
    X(upper_armenian) X(lower_armenian) X(no_open_quote) X(no_close_quote) \
    X(recto) X(verso) X(column_fill) \
    X(page_break_inside) X(page_break_before) X(page_break_after) X(column_break_inside) \
    X(font_synthesis) X(font_synthesis_weight) X(font_synthesis_style) X(font_synthesis_small_caps) \
    X(weight) \
    X(initial_only) X(fullscreen) X(paged) X(slow) X(less) X(more) X(custom) X(font_format) X(font_tech) X(at_rule) X(opentype) X(truetype) X(woff) \
    X(woff2) X(features_opentype) X(variations) X(tan) X(asin) X(acos) X(atan) X(atan2) X(log) X(exp) \
    X(to_zero) \
    X(font_width) X(semi_condensed) X(semi_expanded) X(extra_expanded) X(ultra_expanded) \
    X(download)
