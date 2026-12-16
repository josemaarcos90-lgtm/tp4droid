# The menus' fonts and pictures (src/ui.c), built in as C arrays: tg_ui_sources(target) adds
# src/ui.c and the generated headers to a target.
set(TG_UI_ASSETS
  "ui_font_regular|kUiFontRegular|third_party/fonts/NotoSans-Regular.ttf"
  "ui_font_bold|kUiFontBold|third_party/fonts/NotoSans-Bold.ttf"
  "ui_font_symbols|kUiFontSymbols|third_party/fonts/NotoSansSymbols-subset.ttf"
  "ui_font_symbols2|kUiFontSymbols2|third_party/fonts/NotoSansSymbols2-subset.ttf"
  "ui_font_math|kUiFontMath|third_party/fonts/NotoSansMath-subset.ttf"
  "ui_font_arrows|kUiFontArrows|third_party/fonts/DejaVuSans-subset.ttf"
  "ui_banner|kUiBanner|assets/ui/banner.png"
  "ui_logo|kUiLogo|assets/ui/logo.png"
  "ui_github|kUiGithub|assets/ui/github.png"
)

set(TG_UI_HEADERS "")
foreach(entry ${TG_UI_ASSETS})
  string(REPLACE "|" ";" parts "${entry}")
  list(GET parts 0 header)
  list(GET parts 1 symbol)
  list(GET parts 2 file)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/gen/${header}.h
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_SOURCE_DIR}/${file} -DOUT=${CMAKE_BINARY_DIR}/gen/${header}.h
      -DNAME=${symbol} -P ${CMAKE_SOURCE_DIR}/cmake/bin2h.cmake
    DEPENDS ${CMAKE_SOURCE_DIR}/${file} ${CMAKE_SOURCE_DIR}/cmake/bin2h.cmake)
  list(APPEND TG_UI_HEADERS ${CMAKE_BINARY_DIR}/gen/${header}.h)
endforeach()

function(tg_ui_sources target)
  target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src/ui.c ${TG_UI_HEADERS})
  target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}/gen)
endfunction()
