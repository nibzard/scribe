idf_component_register(SRCS
    "piece_table.cpp"
    "editor_core.cpp"
    "undo_stack.cpp"
    "selection.cpp"
    "line_layout.cpp"
    INCLUDE_DIRS "."
    REQUIRES
        scribe_utils
)
