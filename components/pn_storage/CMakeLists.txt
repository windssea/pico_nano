idf_component_register(SRCS "pn_media.c" "pn_cache_file.c" "pn_journal.c" "pn_reading_stats.c" "pn_blob.c" "pn_recent.c" "pn_favorites.c" "pn_read_marks.c" "pn_network_store.c" "pn_ble_prefs.c" "pn_input_prefs.c" "pn_landscape_prefs.c" "pn_shelf_prefs.c" "pn_home_prefs.c" "pn_scan_dirs.c" "pn_identity.c" "pn_progress.c" "pn_epub_progress.c" "pn_epub_save.c" "pn_layout_profiles.c" "pn_style.c" "pn_font_preferences.c" "pn_save_policy.c" "pn_bookmark.c" "pn_bookmarks.c" "pn_epub_bookmarks.c" "pn_highlights.c" INCLUDE_DIRS "include" REQUIRES pn_core)

# 冷路径保持完整校验，优先节约固件空间。/ Keep all checks while optimizing cold storage paths for size.
set_source_files_properties(
    pn_journal.c pn_reading_stats.c pn_layout_profiles.c pn_recent.c
    pn_favorites.c pn_read_marks.c pn_network_store.c pn_ble_prefs.c
    pn_input_prefs.c pn_landscape_prefs.c pn_shelf_prefs.c pn_home_prefs.c
    pn_scan_dirs.c pn_style.c pn_font_preferences.c pn_bookmarks.c
    pn_epub_bookmarks.c pn_highlights.c
    PROPERTIES COMPILE_OPTIONS "-Os")

# 仅诊断镜像可嵌入私有恢复证据。/ Only diagnostic images may embed local recovery evidence.
if(PN_COUNTER_EVIDENCE_FILE)
    if(NOT CONFIG_PN_TEST_CONSOLE)
        message(FATAL_ERROR "Counter evidence requires the diagnostic console")
    endif()
    include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/pn_counter_evidence.cmake")
    pn_counter_evidence("${CMAKE_CURRENT_LIST_DIR}/pn_journal.c")
endif()

# 私有设备验收专用，默认关闭。/ Opt in only for private device acceptance runs.
if(PN_DIAG_VOLATILE)
    if(NOT CONFIG_PN_TEST_CONSOLE OR NOT PN_DIAG_IMAGE)
        message(FATAL_ERROR "Volatile journals require a diagnostic image with console")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC PN_DIAG_VOLATILE=1)
endif()
