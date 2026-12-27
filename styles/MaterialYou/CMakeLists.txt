# Material 3 look; what is not here comes from Qt's Material style
set_source_files_properties(You.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_library(MaterialYouStyle STATIC)
qt_add_qml_module(MaterialYouStyle
    URI MaterialYou
    VERSION 1.0
    CLASS_NAME MaterialYouPlugin
    IMPORTS QtQuick.Controls.Material
    QML_FILES
        ApplicationWindow.qml
        Button.qml
        ComboBox.qml
        Dialog.qml
        Drawer.qml
        Frame.qml
        GroupBox.qml
        Menu.qml
        ProgressBar.qml
        Switch.qml
        SymbolLabel.qml
        TabBar.qml
        TabButton.qml
        ToolBar.qml
        ToolButton.qml
        ToolTip.qml
        You.qml
)
target_link_libraries(MaterialYouStyle PRIVATE Qt6::Quick Qt6::QuickControls2)
