const tabLayoutGroup = document.querySelector("#tab-layout-group");
const tabLayoutInputs = tabLayoutGroup.querySelectorAll('input[name="tab-layout"]');
const verticalTabsExpandOnHover = document.querySelector("#vertical-tabs-expand-on-hover");
const verticalTabsPosition = document.querySelector("#vertical-tabs-position");
const autohideSidebar = document.querySelector("#autohide-sidebar");
const autohideToolbar = document.querySelector("#autohide-toolbar");
const showSidebarButtonGroup = document.querySelector("#show-sidebar-button-group");
const showBookmarksBar = document.querySelector("#show-bookmarks-bar");
const discardHiddenTabsAfter = document.querySelector("#discard-hidden-tabs-after");
const tabProcesses = document.querySelector("#tab-processes");

let TAB_SETTINGS = {};

const updateVerticalTabsDependentSettings = () => {
    const verticalTabsEnabled = !!TAB_SETTINGS.verticalTabsEnabled && !tabLayoutGroup.classList.contains("hidden");
    verticalTabsExpandOnHover.parentElement.classList.toggle("hidden", !verticalTabsEnabled);
    showSidebarButtonGroup.classList.toggle("hidden", !verticalTabsEnabled);
    autohideSidebar.parentElement.classList.toggle("hidden", !verticalTabsEnabled);
    // With everything in the sidebar there is no toolbar above the page, and it hides along with the sidebar.
    autohideToolbar.parentElement.classList.toggle("hidden", verticalTabsEnabled && !!TAB_SETTINGS.everythingInSidebar);
    // With everything in the sidebar, the sidebar is always on the left.
    verticalTabsPosition.parentElement.classList.toggle(
        "hidden",
        !verticalTabsEnabled || !!TAB_SETTINGS.everythingInSidebar
    );
    showBookmarksBar.parentElement.classList.toggle(
        "hidden",
        verticalTabsEnabled && !!TAB_SETTINGS.everythingInSidebar
    );
};

const loadFeatures = features => {
    // Without vertical tabs, there is no choice of tab layout to make.
    tabLayoutGroup.classList.toggle("hidden", !features?.verticalTabs);
    updateVerticalTabsDependentSettings();
};

const tabLayout = () => {
    if (!TAB_SETTINGS.verticalTabsEnabled) return "horizontal";
    return TAB_SETTINGS.everythingInSidebar ? "sidebar" : "vertical";
};

const loadSettings = settings => {
    if (!Object.hasOwn(settings, "tabs")) {
        return;
    }

    TAB_SETTINGS = settings.tabs || {};

    const layout = tabLayout();
    for (const input of tabLayoutInputs) input.checked = input.value === layout;
    verticalTabsExpandOnHover.checked = !!TAB_SETTINGS.verticalTabsExpandOnHover;
    verticalTabsPosition.value = TAB_SETTINGS.verticalTabsPosition || "left";
    autohideSidebar.checked = !!TAB_SETTINGS.autohideSidebar;
    autohideToolbar.checked = !!TAB_SETTINGS.autohideToolbar;
    const discardMinutes = String(TAB_SETTINGS.discardHiddenTabsAfterMinutes ?? 120);
    // A value set outside this page, such as in the settings file, gets an option of its own, so the menu shows it.
    if (![...discardHiddenTabsAfter.options].some(option => option.value === discardMinutes)) {
        discardHiddenTabsAfter.add(new Option(`After ${discardMinutes} minutes`, discardMinutes));
    }
    discardHiddenTabsAfter.value = discardMinutes;
    tabProcesses.value = TAB_SETTINGS.tabProcesses || "perOrigin";
    updateVerticalTabsDependentSettings();
};

function saveTabSettings() {
    ladybird.sendMessage("setTabSettings", TAB_SETTINGS);
}

for (const input of tabLayoutInputs) {
    input.addEventListener("change", () => {
        if (!input.checked) return;
        TAB_SETTINGS.verticalTabsEnabled = input.value !== "horizontal";
        TAB_SETTINGS.everythingInSidebar = input.value === "sidebar";
        updateVerticalTabsDependentSettings();
        saveTabSettings();
    });
}

verticalTabsExpandOnHover.addEventListener("change", () => {
    TAB_SETTINGS.verticalTabsExpandOnHover = verticalTabsExpandOnHover.checked;
    saveTabSettings();
});

autohideSidebar.addEventListener("change", () => {
    TAB_SETTINGS.autohideSidebar = autohideSidebar.checked;
    saveTabSettings();
});

autohideToolbar.addEventListener("change", () => {
    TAB_SETTINGS.autohideToolbar = autohideToolbar.checked;
    saveTabSettings();
});

verticalTabsPosition.addEventListener("change", () => {
    TAB_SETTINGS.verticalTabsPosition = verticalTabsPosition.value;
    saveTabSettings();
});

discardHiddenTabsAfter.addEventListener("change", () => {
    TAB_SETTINGS.discardHiddenTabsAfterMinutes = Number(discardHiddenTabsAfter.value);
    saveTabSettings();
});

tabProcesses.addEventListener("change", () => {
    TAB_SETTINGS.tabProcesses = tabProcesses.value;
    saveTabSettings();
});

document.addEventListener("WebUIMessage", event => {
    if (event.detail.name === "loadFeatures") {
        loadFeatures(event.detail.data);
    } else if (event.detail.name === "loadSettings") {
        loadSettings(event.detail.data);
    }
});
