idf_component_register(SRCS pn_install_proof.c pn_source_blocks.c pn_bootstrap.c pn_reading_store.c pn_resume.c pn_semantic_file.c pn_hot_session.c pn_identity_cache.c pn_page_bitmap.c pn_reader_toolbar.c pn_page_index.c pn_turn_transition.c pn_reader.c pn_reader_app.c pn_reader_input.c pn_shake_turn.c pn_vertical.c pn_reader_chrome.c pn_bookmark_ui.c pn_dict_ui.c pn_footnote_ui.c pn_style_ui.c pn_jump_ui.c pn_font_ui.c pn_epub_page.c pn_epub_image.c pn_epub_svg.c pn_epub_image_cache.c pn_epub_reader.c pn_epub_app.c pn_toc_ui.c pn_transfer_view.c pn_transfer_hub.c pn_online_ui.c pn_usb_view.c INCLUDE_DIRS include REQUIRES pn_personalization pn_transfer pn_text pn_storage pn_font pn_display pn_format pn_image pn_library pn_widgets pn_qr pn_cjson esp_hw_support)

# 菜单绘制按体积优化，正文排版和渲染仍使用 O2。/ Optimize menu drawing for size while leaving body layout and rendering at O2.
if(NOT PN_DIAG_IMAGE)
    set_source_files_properties(
        pn_jump_ui.c pn_reader_toolbar.c pn_style_ui.c pn_font_ui.c pn_bookmark_ui.c
        pn_online_ui.c pn_dict_ui.c pn_toc_ui.c pn_footnote_ui.c pn_reader_chrome.c
        pn_transfer_view.c pn_transfer_hub.c pn_usb_view.c
        PROPERTIES COMPILE_OPTIONS "-Os")
endif()

# 阻止单函数用掉产品任务一半以上栈；累计调用深度仍需真机水位验证。/ Reject frames exceeding half the product task stack; validate cumulative depth on-device.
target_compile_options(${COMPONENT_LIB} PRIVATE -Werror=frame-larger-than=16384 -fstack-usage)

# 仅管理、持久化和调度按体积优化。/ Favor size for management, persistence and scheduling.
set_source_files_properties(pn_identity_cache.c pn_install_proof.c pn_reading_store.c pn_hot_session.c pn_bootstrap.c PROPERTIES COMPILE_OPTIONS "-Os")
