# FlameBird's own sources for the Qt UI. UI/Qt/CMakeLists.txt includes this file once, right after it declares
# ladybird_impl, so that FlameBird's files are not listed among Ladybird's.
target_sources(ladybird_impl PRIVATE
    FlameBird/ApplicationSpacesAndMedia.cpp
    FlameBird/BookmarksBarSidebar.cpp
    FlameBird/BrowserWindowPopupBar.cpp
    FlameBird/BrowserWindowSidebar.cpp
    FlameBird/BrowserWindowSidebarFolders.cpp
    FlameBird/BrowserWindowSpaces.cpp
    FlameBird/CommandBar.cpp
    FlameBird/CustomizeSidebar.cpp
    FlameBird/EssentialsStore.cpp
    FlameBird/MediaCard.cpp
    FlameBird/SidebarPictureInPicture.cpp
    FlameBird/SpaceColorPicker.cpp
    FlameBird/SpaceEditor.cpp
    FlameBird/SpaceIcons.cpp
    FlameBird/SpaceStore.cpp
    FlameBird/TabBarContextMenu.cpp
    FlameBird/TabBarDropTargets.cpp
    FlameBird/TabBarEssentials.cpp
    FlameBird/TabBarSidebarFolders.cpp
    FlameBird/TabPinnedUrl.cpp
    FlameBird/TabWidgetAutoHide.cpp
    FlameBird/TabWidgetMediaCenter.cpp
    FlameBird/TabWidgetSpaces.cpp
    FlameBird/TabWidgetSplitView.cpp
)
