# The browser's fonts, as they are in their files, how things look when a page doesn't say anything about it, and the start page.
# The first fonts have letters as wide as those of Arial, Times and Courier. The last ones have thousands of symbols, and
# emojis in color.
.macro font name, file
    .global font_\name, font_\name\()_end
    .balign 4
font_\name:
    .incbin "\file"
font_\name\()_end:
.endm

.section .rodata
font sans, "LiberationSans-Regular.ttf"
font sans_bold, "LiberationSans-Bold.ttf"
font sans_italic, "LiberationSans-Italic.ttf"
font sans_bold_italic, "LiberationSans-BoldItalic.ttf"
font serif, "LiberationSerif-Regular.ttf"
font serif_bold, "LiberationSerif-Bold.ttf"
font serif_italic, "LiberationSerif-Italic.ttf"
font serif_bold_italic, "LiberationSerif-BoldItalic.ttf"
font mono, "LiberationMono-Regular.ttf"
font mono_bold, "LiberationMono-Bold.ttf"
font mono_italic, "LiberationMono-Italic.ttf"
font mono_bold_italic, "LiberationMono-BoldItalic.ttf"
font symbols_file, "DejaVuSans.ttf"
font emojis_file, "twemoji.woff2"

.global browser_css, browser_css_end
browser_css:
    .incbin "browser.css"
browser_css_end:

.global start_page, start_page_end
start_page:
    .incbin "start.html"
start_page_end:

.global prelude_js, prelude_js_end
prelude_js:
    .incbin "js/start.js"
    .incbin "js/events.js"
    .incbin "js/dom.js"
    .incbin "js/window.js"
    .incbin "js/fields.js"
    .incbin "js/url.js"
    .incbin "js/style.js"
    .incbin "js/view.js"
    .incbin "js/svg.js"
    .incbin "js/watch.js"
    .incbin "js/trees.js"
    .incbin "js/data.js"
    .incbin "js/parts.js"
    .incbin "js/shadow.js"
    .incbin "js/xpath.js"
    .incbin "js/motion.js"
    .incbin "js/input.js"
    .incbin "js/net.js"
    .incbin "js/fonts.js"
    .incbin "js/more.js"
    .incbin "js/frames.js"
    .incbin "js/extras.js"
    .incbin "js/end.js"
prelude_js_end:
    .byte 0

.section .note.GNU-stack, "", @progbits
