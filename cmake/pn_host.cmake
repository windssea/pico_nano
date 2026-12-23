set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
option(PN_SANITIZERS "Enable address and undefined-behavior sanitizers" OFF)
add_subdirectory(${PN_ROOT}/components/pn_freetype ${CMAKE_CURRENT_BINARY_DIR}/pn-freetype)
add_subdirectory(${PN_ROOT}/components/pn_zlib ${CMAKE_CURRENT_BINARY_DIR}/pn-zlib)
add_subdirectory(${PN_ROOT}/components/pn_expat ${CMAKE_CURRENT_BINARY_DIR}/pn-expat)
add_subdirectory(${PN_ROOT}/components/pn_spng ${CMAKE_CURRENT_BINARY_DIR}/pn-spng)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_subdirectory(${PN_ROOT}/components/pn_cjson ${CMAKE_CURRENT_BINARY_DIR}/pn-cjson)
set(ui_font_c ${CMAKE_CURRENT_BINARY_DIR}/pn_ui_font.c)
add_custom_command(OUTPUT ${ui_font_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_font_view.py ${PN_ROOT}/assets/fonts/read-pico-ui.ttf ${PN_ROOT}/assets/fonts/read-pico-reading.ttf ${ui_font_c} --report ${CMAKE_CURRENT_BINARY_DIR}/pn_font_view.json DEPENDS ${PN_ROOT}/tools/embed_font_view.py ${PN_ROOT}/assets/fonts/read-pico-ui.ttf ${PN_ROOT}/assets/fonts/read-pico-reading.ttf VERBATIM)
set(reading_font_c ${CMAKE_CURRENT_BINARY_DIR}/pn_reading_font.c)
add_custom_command(OUTPUT ${reading_font_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/fonts/read-pico-reading.ttf ${reading_font_c} pn_reading_font --deflate-blocks 32768 DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/fonts/read-pico-reading.ttf VERBATIM)
set(harmony_font_c ${CMAKE_CURRENT_BINARY_DIR}/pn_harmony_font.c)
add_custom_command(OUTPUT ${harmony_font_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/fonts/HarmonyOS_Sans_Regular.ttf ${harmony_font_c} pn_harmony_font --deflate-blocks 32768 DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/fonts/HarmonyOS_Sans_Regular.ttf VERBATIM)
set(sudoku_c ${CMAKE_CURRENT_BINARY_DIR}/pn_sudoku_bank.c)
add_custom_command(OUTPUT ${sudoku_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/sudoku/bank/puzzles.pnsd ${sudoku_c} pn_sudoku_bank --pnsd-per-tier 100 --deflate DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/sudoku/bank/puzzles.pnsd VERBATIM)
set(sokoban_c ${CMAKE_CURRENT_BINARY_DIR}/pn_sokoban_bank.c)
add_custom_command(OUTPUT ${sokoban_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/sokoban/levels.pnsk ${sokoban_c} pn_sokoban_bank --deflate DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/sokoban/levels.pnsk VERBATIM)
set(nonogram_c ${CMAKE_CURRENT_BINARY_DIR}/pn_nonogram_bank.c)
add_custom_command(OUTPUT ${nonogram_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/nonogram/puzzles.pnng ${nonogram_c} pn_nonogram_bank --deflate DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/nonogram/puzzles.pnng VERBATIM)
set(xiangqi_c ${CMAKE_CURRENT_BINARY_DIR}/pn_xiangqi_bank.c)
add_custom_command(OUTPUT ${xiangqi_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/xiangqi/endgames.pnxq ${xiangqi_c} pn_xiangqi_bank --deflate DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/xiangqi/endgames.pnxq VERBATIM)
set(klotski_c ${CMAKE_CURRENT_BINARY_DIR}/pn_klotski_bank.c)
add_custom_command(OUTPUT ${klotski_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/klotski/puzzles.pnkl ${klotski_c} pn_klotski_bank --deflate DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/klotski/puzzles.pnkl VERBATIM)
set(tsumego_c ${CMAKE_CURRENT_BINARY_DIR}/pn_tsumego_bank.c)
set(shelf_art_c ${CMAKE_CURRENT_BINARY_DIR}/pn_shelf_art.c)
add_custom_command(OUTPUT ${tsumego_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/tsumego/puzzles.pntg ${tsumego_c} pn_tsumego_bank --deflate DEPENDS ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/tsumego/puzzles.pntg VERBATIM)
add_custom_command(OUTPUT ${shelf_art_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/embed_shelf_art.py ${PN_ROOT}/assets/bookshelf/bindings.pn4 ${shelf_art_c} DEPENDS ${PN_ROOT}/tools/embed_shelf_art.py ${PN_ROOT}/tools/embed_binary.py ${PN_ROOT}/assets/bookshelf/bindings.pn4 VERBATIM)
set(art_c ${CMAKE_CURRENT_BINARY_DIR}/pn_firmware_art.c)
file(GLOB art_cover_sources CONFIGURE_DEPENDS "${PN_ROOT}/assets/image/bookPic/*.png" "${PN_ROOT}/assets/image/bg/*.png")
add_custom_command(OUTPUT ${art_c} COMMAND ${Python3_EXECUTABLE} ${PN_ROOT}/tools/build_firmware_art.py "${PN_ROOT}/assets/image/水墨熊猫阅读时光.png" ${PN_ROOT}/assets/image/bookPic "${PN_ROOT}/assets/image/书签背景.png" ${art_c} ${CMAKE_CURRENT_BINARY_DIR}/pn_firmware_art.json DEPENDS ${PN_ROOT}/tools/build_firmware_art.py ${PN_ROOT}/tools/build_brand_image.py "${PN_ROOT}/assets/image/水墨熊猫阅读时光.png" "${PN_ROOT}/assets/image/书签背景.png" ${art_cover_sources} VERBATIM)
add_library(pn_core STATIC ${ui_font_c} ${reading_font_c} ${harmony_font_c} ${art_c} ${sudoku_c} ${sokoban_c} ${nonogram_c} ${xiangqi_c} ${klotski_c} ${tsumego_c} ${shelf_art_c}
    ${PN_ROOT}/components/pn_image/pn_builtin_art.c
    ${PN_ROOT}/components/pn_update/pn_update.c
    ${PN_ROOT}/components/pn_personalization/pn_brand_image.c
    ${PN_ROOT}/components/pn_qr/pn_qr.c
    ${PN_ROOT}/components/pn_qr/vendor/qrcodegen.c
    ${PN_ROOT}/components/pn_reader/pn_transfer_view.c
    ${PN_ROOT}/components/pn_reader/pn_transfer_hub.c
    ${PN_ROOT}/components/pn_reader/pn_online_ui.c
    ${PN_ROOT}/components/pn_reader/pn_usb_view.c
    ${PN_ROOT}/components/pn_transfer/pn_transfer_worker.c
    ${PN_ROOT}/components/pn_transfer/pn_transfer_service.c
    ${PN_ROOT}/components/pn_transfer/pn_transfer_receive.c
    ${PN_ROOT}/components/pn_transfer/pn_upload.c
    ${PN_ROOT}/components/pn_transfer/pn_upload_files.c
    ${PN_ROOT}/components/pn_transfer/pn_upload_validate.c
    ${PN_ROOT}/components/pn_image/pn_png.c
    ${PN_ROOT}/components/pn_image/pn_jpeg.c
    ${PN_ROOT}/components/pn_image/pn_image.c
    ${PN_ROOT}/components/pn_reader/pn_epub_image.c
    ${PN_ROOT}/components/pn_reader/pn_epub_svg.c
    ${PN_ROOT}/components/pn_reader/pn_epub_image_cache.c
    ${PN_ROOT}/components/pn_reader/pn_epub_reader.c
    ${PN_ROOT}/components/pn_reader/pn_epub_app.c
    ${PN_ROOT}/components/pn_reader/pn_bootstrap.c
    ${PN_ROOT}/components/pn_reader/pn_install_proof.c
    ${PN_ROOT}/components/pn_reader/pn_source_blocks.c
    ${PN_ROOT}/components/pn_reader/pn_reading_store.c
    ${PN_ROOT}/components/pn_reader/pn_resume.c
    ${PN_ROOT}/components/pn_reader/pn_semantic_file.c
    ${PN_ROOT}/components/pn_reader/pn_page_bitmap.c
    ${PN_ROOT}/components/pn_reader/pn_hot_session.c
    ${PN_ROOT}/components/pn_reader/pn_identity_cache.c
    ${PN_ROOT}/components/pn_reader/pn_turn_transition.c
    ${PN_ROOT}/components/pn_reader/pn_footnote_ui.c
    ${PN_ROOT}/components/pn_reader/pn_toc_ui.c
    ${PN_ROOT}/components/pn_format/pn_zip.c
    ${PN_ROOT}/components/pn_format/pn_resource.c
    ${PN_ROOT}/components/pn_format/pn_xml.c
      ${PN_ROOT}/components/pn_format/pn_xml_diagnostic.c
    ${PN_ROOT}/components/pn_format/pn_epub.c
    ${PN_ROOT}/components/pn_format/pn_toc.c
    ${PN_ROOT}/components/pn_format/pn_xhtml.c
    ${PN_ROOT}/components/pn_format/pn_stardict.c
    ${PN_ROOT}/components/pn_library/pn_catalog_index.c
    ${PN_ROOT}/components/pn_library/pn_catalog.c
    ${PN_ROOT}/components/pn_library/pn_cover.c
    ${PN_ROOT}/components/pn_library/pn_opening_view.c
    ${PN_ROOT}/components/pn_personalization/pn_paper.c
    ${PN_ROOT}/components/pn_personalization/pn_style_fonts.c
    ${PN_ROOT}/components/pn_personalization/pn_background_gallery.c
    ${PN_ROOT}/components/pn_personalization/pn_wallpaper.c
    ${PN_ROOT}/components/pn_personalization/pn_bookmark_lock.c
    ${PN_ROOT}/components/pn_personalization/pn_chinese_calendar.c
    ${PN_ROOT}/components/pn_personalization/pn_wallpaper_ui.c
    ${PN_ROOT}/components/pn_personalization/pn_font_manage.c
    ${PN_ROOT}/components/pn_personalization/pn_status_bar_ui.c
    ${PN_ROOT}/components/pn_personalization/pn_settings_ui.c
    ${PN_ROOT}/components/pn_personalization/pn_layout_picker.c
    ${PN_ROOT}/components/pn_personalization/pn_reading_rails.c
    ${PN_ROOT}/components/pn_personalization/pn_typeset_panel.c
    ${PN_ROOT}/components/pn_personalization/pn_chapter_graphic.c
    ${PN_ROOT}/components/pn_personalization/pn_chapter_press.c
    ${PN_ROOT}/components/pn_personalization/pn_chapter_art.c
    ${PN_ROOT}/components/pn_library/pn_zbank.c
    ${PN_ROOT}/components/pn_library/pn_sudoku.c
    ${PN_ROOT}/components/pn_library/pn_sudoku_ui.c
    ${PN_ROOT}/components/pn_library/pn_sokoban.c
    ${PN_ROOT}/components/pn_library/pn_sokoban_ui.c
    ${PN_ROOT}/components/pn_library/pn_minesweeper.c
    ${PN_ROOT}/components/pn_library/pn_minesweeper_ui.c
    ${PN_ROOT}/components/pn_library/pn_nonogram.c
    ${PN_ROOT}/components/pn_library/pn_nonogram_ui.c
    ${PN_ROOT}/components/pn_library/pn_xiangqi.c
    ${PN_ROOT}/components/pn_library/pn_xiangqi_ui.c
    ${PN_ROOT}/components/pn_library/pn_klotski.c
    ${PN_ROOT}/components/pn_library/pn_klotski_ui.c
    ${PN_ROOT}/components/pn_library/pn_tsumego.c
    ${PN_ROOT}/components/pn_library/pn_tsumego_ui.c
    ${PN_ROOT}/components/pn_library/pn_scoundrel.c
    ${PN_ROOT}/components/pn_library/pn_scoundrel_ui.c
    ${PN_ROOT}/components/pn_library/pn_shelf_view.c
    ${PN_ROOT}/components/pn_library/pn_stats_view.c
    ${PN_ROOT}/components/pn_library/pn_excerpts_ui.c
    ${PN_ROOT}/components/pn_library/pn_menu_cache.c
    ${PN_ROOT}/components/pn_library/pn_search_ui.c
    ${PN_ROOT}/components/pn_library/pn_book_actions.c
    ${PN_ROOT}/components/pn_library/pn_file_manager.c
    ${PN_ROOT}/components/pn_widgets/pn_widgets.c
    ${PN_ROOT}/components/pn_widgets/pn_loading.c
    ${PN_ROOT}/components/pn_widgets/pn_feedback.c
    ${PN_ROOT}/components/pn_widgets/pn_feedback_idle.c
    ${PN_ROOT}/components/pn_widgets/pn_gfx.c
    ${PN_ROOT}/components/pn_widgets/pn_icons.c
    ${PN_ROOT}/components/pn_widgets/pn_focus.c
    ${PN_ROOT}/components/pn_widgets/pn_keyboard.c
    ${PN_ROOT}/components/pn_widgets/pn_pinyin_ime.c
    ${PN_ROOT}/components/pn_library/pn_font_preview.c
    ${PN_ROOT}/components/pn_font/pn_font.c
    ${PN_ROOT}/components/pn_font/pn_font_blob.c
    ${PN_ROOT}/components/pn_font/pn_font_zbank.c
    ${PN_ROOT}/components/pn_font/pn_font_chain.c
    ${PN_ROOT}/components/pn_font/pn_font_asset.c
    ${PN_ROOT}/components/pn_font/pn_font_set.c
    ${PN_ROOT}/components/pn_reader/pn_reader.c
    ${PN_ROOT}/components/pn_reader/pn_page_index.c
    ${PN_ROOT}/components/pn_reader/pn_epub_page.c
    ${PN_ROOT}/components/pn_reader/pn_reader_app.c
    ${PN_ROOT}/components/pn_reader/pn_reader_input.c
    ${PN_ROOT}/components/pn_reader/pn_shake_turn.c
    ${PN_ROOT}/components/pn_reader/pn_reader_toolbar.c
    ${PN_ROOT}/components/pn_reader/pn_vertical.c
    ${PN_ROOT}/components/pn_reader/pn_reader_chrome.c
    ${PN_ROOT}/components/pn_reader/pn_bookmark_ui.c
    ${PN_ROOT}/components/pn_reader/pn_dict_ui.c
    ${PN_ROOT}/components/pn_reader/pn_style_ui.c
    ${PN_ROOT}/components/pn_reader/pn_jump_ui.c
    ${PN_ROOT}/components/pn_reader/pn_font_ui.c
    ${PN_ROOT}/components/pn_core/pn_alloc.c
    ${PN_ROOT}/components/pn_core/pn_scene.c
    ${PN_ROOT}/components/pn_core/pn_receive.c
    ${PN_ROOT}/components/pn_core/pn_profile.c
    ${PN_ROOT}/components/pn_core/pn_cancel.c
    ${PN_ROOT}/components/pn_core/pn_async.c
    ${PN_ROOT}/components/pn_core/pn_crc32.c
    ${PN_ROOT}/components/pn_core/pn_orientation.c
    ${PN_ROOT}/components/pn_ui/pn_frame.c
    ${PN_ROOT}/components/pn_ui/pn_frame_lease.c
    ${PN_ROOT}/components/pn_ui/pn_tap.c
    ${PN_ROOT}/components/pn_ui/pn_key.c
    ${PN_ROOT}/components/pn_ui/pn_test_console.c
    ${PN_ROOT}/components/pn_storage/pn_media.c
    ${PN_ROOT}/components/pn_storage/pn_cache_file.c
    ${PN_ROOT}/components/pn_storage/pn_journal.c
    ${PN_ROOT}/components/pn_storage/pn_reading_stats.c
    ${PN_ROOT}/components/pn_storage/pn_blob.c
    ${PN_ROOT}/components/pn_storage/pn_recent.c
    ${PN_ROOT}/components/pn_storage/pn_favorites.c
    ${PN_ROOT}/components/pn_storage/pn_read_marks.c
    ${PN_ROOT}/components/pn_storage/pn_home_prefs.c
    ${PN_ROOT}/components/pn_storage/pn_scan_dirs.c
    ${PN_ROOT}/components/pn_storage/pn_network_store.c
    ${PN_ROOT}/components/pn_storage/pn_ble_prefs.c
    ${PN_ROOT}/components/pn_ble_turner/pn_ble_turner.c
    ${PN_ROOT}/components/pn_ble_turner/pn_ble_decode.c
    ${PN_ROOT}/components/pn_storage/pn_input_prefs.c
    ${PN_ROOT}/components/pn_storage/pn_landscape_prefs.c
    ${PN_ROOT}/components/pn_storage/pn_shelf_prefs.c
    ${PN_ROOT}/components/pn_storage/pn_identity.c
    ${PN_ROOT}/components/pn_storage/pn_progress.c
    ${PN_ROOT}/components/pn_storage/pn_epub_progress.c
    ${PN_ROOT}/components/pn_storage/pn_epub_save.c
    ${PN_ROOT}/components/pn_storage/pn_layout_profiles.c
    ${PN_ROOT}/components/pn_storage/pn_style.c
    ${PN_ROOT}/components/pn_storage/pn_font_preferences.c
    ${PN_ROOT}/components/pn_storage/pn_save_policy.c
    ${PN_ROOT}/components/pn_storage/pn_bookmark.c
    ${PN_ROOT}/components/pn_storage/pn_bookmarks.c
    ${PN_ROOT}/components/pn_storage/pn_epub_bookmarks.c
    ${PN_ROOT}/components/pn_storage/pn_highlights.c
    ${PN_ROOT}/components/pn_display/pn_scheduler.c
    ${PN_ROOT}/components/pn_display/pn_follow.c
    ${PN_ROOT}/components/pn_display/pn_ripple.c
    ${PN_ROOT}/components/pn_widgets/pn_list_motion.c
    ${PN_ROOT}/components/pn_text/pn_text.c
    ${PN_ROOT}/components/pn_text/pn_layout.c
    ${PN_ROOT}/components/pn_text/pn_text_file.c)
target_include_directories(pn_core PUBLIC
    ${PN_ROOT}/components/pn_core/include
    ${PN_ROOT}/components/pn_ui/include
    ${PN_ROOT}/components/pn_storage/include
    ${PN_ROOT}/components/pn_display/include
    ${PN_ROOT}/components/pn_text/include
    ${PN_ROOT}/components/pn_font/include
    ${PN_ROOT}/components/pn_reader/include
    ${PN_ROOT}/components/pn_library/include
    ${PN_ROOT}/components/pn_widgets/include
    ${PN_ROOT}/components/pn_personalization/include
    ${PN_ROOT}/components/pn_ble_turner/include)
target_include_directories(pn_core PUBLIC ${PN_ROOT}/components/pn_format/include)
target_include_directories(pn_core PUBLIC ${PN_ROOT}/components/pn_update/include)
target_include_directories(pn_core PUBLIC ${PN_ROOT}/components/pn_image/include)
target_link_libraries(pn_core PUBLIC pn_freetype pn_expat pn_spng pn_zlib m)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pn_core PUBLIC -Wall -Wextra -Wpedantic -Werror)
    if(PN_SANITIZERS)
        target_compile_options(pn_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(pn_core PUBLIC -fsanitize=address,undefined)
    endif()
elseif(PN_SANITIZERS)
    message(FATAL_ERROR "PN_SANITIZERS requires GCC or Clang")
endif()

add_library(pn_lfs_core STATIC ${PN_ROOT}/components/pn_littlefs/vendor/src/littlefs/lfs.c ${PN_ROOT}/components/pn_littlefs/vendor/src/littlefs/lfs_util.c)
target_include_directories(pn_lfs_core PUBLIC ${PN_ROOT}/components/pn_littlefs/vendor/src/littlefs)
target_compile_definitions(pn_lfs_core PRIVATE LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR)
if(PN_SANITIZERS)
    target_compile_options(pn_lfs_core PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(pn_lfs_core PUBLIC -fsanitize=address,undefined)
endif()

set(PN_JPEG_ROOT ${PN_ROOT}/components/pn_jpeg)
include(${PN_JPEG_ROOT}/sources.cmake)
add_library(pn_jpeg STATIC ${PN_JPEG_SOURCES} ${PN_JPEG_ROOT}/pn_jpeg_memory.c)
target_include_directories(pn_jpeg PUBLIC ${PN_JPEG_ROOT}/vendor/src ${PN_JPEG_ROOT}/config PRIVATE ${PN_ROOT}/components/pn_core/include)
if(PN_SANITIZERS)
    target_compile_options(pn_jpeg PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(pn_jpeg PUBLIC -fsanitize=address,undefined)
endif()
target_link_libraries(pn_core PUBLIC pn_jpeg)
target_compile_definitions(pn_jpeg PRIVATE _POSIX_C_SOURCE=200809L)

target_include_directories(pn_core PUBLIC ${PN_ROOT}/components/pn_transfer/include)
find_package(Threads REQUIRED)
target_link_libraries(pn_core PUBLIC Threads::Threads)

target_include_directories(pn_core PUBLIC ${PN_ROOT}/components/pn_qr/include PRIVATE ${PN_ROOT}/components/pn_qr/vendor)

target_link_libraries(pn_core PUBLIC pn_cjson)

if(PN_COUNTER_EVIDENCE_FILE)
    include("${PN_ROOT}/cmake/pn_counter_evidence.cmake")
    pn_counter_evidence("${PN_ROOT}/components/pn_storage/pn_journal.c")
endif()
