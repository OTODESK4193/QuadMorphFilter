// ==========================================
// UI/PresetBrowser.h   （V1.1.0 新規 / LIFT-X の PresetBrowser を移植）
//
//  3 カラムのプリセットブラウザ
//   ・左  : カテゴリ（All / Factory / User / Favorites）
//   ・中央: サブカテゴリ（Factory の分類、または保存時のフォルダ名）
//   ・右  : 検索ボックス ＋ 一覧（★ でお気に入り／1 クリックで即読込）
//   ・下  : 名前入力 ＋ サブカテゴリ入力 ＋ Save / Init / Close
//
//  ユーザープリセットは presetDir 以下の *.xml。サブカテゴリ＝サブフォルダ名。
//  お気に入りは presetDir/_favorites.txt に 1 行 1 件で保存する。
//  Factory は "factory::<index>" という ID で同じファイルに混ぜて記録する。
// ==========================================
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

#include "ColorPalette.h"

class PresetBrowser : public juce::Component
{
public:
    std::function<void(const juce::File&)> onLoad;        // ユーザープリセット読込
    std::function<void()> onInit;                          // Init（既定値へ）
    std::function<void(const juce::String& name, const juce::String& subCat)> onSave;
    std::function<void()> onClose;
    std::function<void(int)> onLoadFactory;                // Factory を index で読込

    struct FactoryItem { juce::String name, category; int index = 0; };
    void setFactoryPresets(const juce::Array<FactoryItem>& items) { factoryAll = items; refresh(); }

    explicit PresetBrowser(juce::File presetDir) : rootDir(presetDir)
    {
        catModel.owner = this; subModel.owner = this; fileModel.owner = this;
        categories = { "All", "Factory", "User", "Favorites" };

        catList.setModel(&catModel); subList.setModel(&subModel); fileList.setModel(&fileModel);
        catList.setRowHeight(34); subList.setRowHeight(28); fileList.setRowHeight(26);
        for (auto* l : { &catList, &subList, &fileList }) addAndMakeVisible(*l);

        addAndMakeVisible(searchBox);
        searchBox.onTextChange = [this] { updateFiles(); };
        addAndMakeVisible(nameBox);
        addAndMakeVisible(subBox);

        addAndMakeVisible(randomBtn); randomBtn.setButtonText("Random");
        addAndMakeVisible(saveBtn);   saveBtn.setButtonText("Save");
        addAndMakeVisible(initBtn);   initBtn.setButtonText("Init");
        addAndMakeVisible(closeBtn);  closeBtn.setButtonText("Close");

        refreshTheme();

        // ヘッダーの RANDOM は「新しいパッチを作る」ボタン。
        // こちらは「今見えている一覧から 1 つ選んで読む」ボタンで別物。
        randomBtn.setTooltip("Load a random preset from the list you are currently viewing. "
                             "Category, subcategory and search filters all apply, so you can "
                             "shuffle within just one category.");

        randomBtn.onClick = [this] { pickRandomPreset(); };
        saveBtn.onClick = [this] { doSave(); };
        initBtn.onClick = [this] { if (onInit) onInit(); };
        closeBtn.onClick = [this] { if (onClose) onClose(); };

        refresh();
    }

    void refresh() { scan(); updateSubCategories(); }

    /** Re-apply colours on theme switch (including Ableton Light high-contrast mode). */
    void refreshTheme()
    {
        const auto catBg  = QMColors::isLight ? QMColors::panel.darker(0.10f) : QMColors::well;
        const auto subBg  = QMColors::isLight ? QMColors::panel.darker(0.05f) : QMColors::well.brighter(0.03f);
        const auto fileBg = QMColors::isLight ? QMColors::panel               : QMColors::well.brighter(0.06f);
        catList.setColour(juce::ListBox::backgroundColourId, catBg);
        subList.setColour(juce::ListBox::backgroundColourId, subBg);
        fileList.setColour(juce::ListBox::backgroundColourId, fileBg);

        auto styleEdit = [](juce::TextEditor& e, const juce::String& hint)
        {
            e.setColour(juce::TextEditor::backgroundColourId,
                        QMColors::isLight ? QMColors::well : QMColors::well);
            e.setColour(juce::TextEditor::textColourId, QMColors::text);
            e.setColour(juce::TextEditor::outlineColourId, QMColors::panelLine);
            e.setColour(juce::TextEditor::focusedOutlineColourId, QMColors::accentFilter);
            e.applyColourToAllText(QMColors::text, true);
            e.setTextToShowWhenEmpty(hint, QMColors::textDim);
            e.repaint();
        };
        styleEdit(searchBox, "Search...");
        styleEdit(nameBox,   "Preset name");
        styleEdit(subBox,    "Subcategory (optional)");

        auto styleBtn = [](juce::TextButton& b, juce::Colour on)
        {
            b.setColour(juce::TextButton::buttonColourId, QMColors::track);
            b.setColour(juce::TextButton::buttonOnColourId, on);
            b.setColour(juce::TextButton::textColourOffId, QMColors::text);
            b.setColour(juce::TextButton::textColourOnId, QMColors::text);
            b.repaint();
        };
        styleBtn(randomBtn, QMColors::peach);
        styleBtn(saveBtn,   QMColors::accentMorph);
        styleBtn(initBtn,   QMColors::accentFilter);
        styleBtn(closeBtn,  QMColors::rose);

        catList.repaint();
        subList.repaint();
        fileList.repaint();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(QMColors::panel);
        g.setColour(QMColors::panelLine);
        g.drawRect(getLocalBounds(), 1);

        g.setColour(QMColors::textDim);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText("CATEGORY", colX(0) + 8, 4, 120, 14, juce::Justification::left);
        g.drawText("SUBCATEGORY", colX(1) + 8, 4, 160, 14, juce::Justification::left);
        g.drawText("PRESETS", colX(2) + 8, 4, 120, 14, juce::Justification::left);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(4);
        area.removeFromTop(18);
        auto bottom = area.removeFromBottom(30);
        area.removeFromBottom(4);

        // 右から Close / Init / Save / Random。
        // Random を Save の左に置き、その分だけ名前欄を詰める。
        closeBtn.setBounds(bottom.removeFromRight(62).reduced(2));
        initBtn.setBounds(bottom.removeFromRight(56).reduced(2));
        saveBtn.setBounds(bottom.removeFromRight(56).reduced(2));
        randomBtn.setBounds(bottom.removeFromRight(72).reduced(2));
        subBox.setBounds(bottom.removeFromRight(150).reduced(2));
        nameBox.setBounds(bottom.reduced(2));

        const int w = area.getWidth() / 5;
        catList.setBounds(area.removeFromLeft(w).reduced(2));
        subList.setBounds(area.removeFromLeft(w + w / 2).reduced(2));
        searchBox.setBounds(area.removeFromTop(26).reduced(2));
        fileList.setBounds(area.reduced(2));
    }

    /** 外部（エディタ）から現在のプリセットを設定してハイライトを同期する */
    void setCurrentFile(const juce::File& f)
    {
        currentFile = f; currentFactoryIndex = -1; revealCurrent();
    }
    void setCurrentFactory(int idx)
    {
        currentFactoryIndex = idx; currentFile = juce::File(); revealCurrent();
    }

private:
    int colX(int i) const
    {
        const int w = (getWidth() - 8) / 5;
        return i == 0 ? 4 : i == 1 ? 4 + w : 4 + w + w + w / 2;
    }

    juce::File rootDir;
    juce::ListBox catList{ "cat", nullptr }, subList{ "sub", nullptr }, fileList{ "file", nullptr };
    juce::TextEditor searchBox, nameBox, subBox;
    juce::TextButton randomBtn, saveBtn, initBtn, closeBtn;
    juce::Random rng;        // ランダム選択用

    juce::StringArray categories, subCategories, favorites, pendingRemovals;
    int selCat = 0, selSub = 0;
    juce::File currentFile;
    int currentFactoryIndex = -1;

    struct PItem { juce::File file; juce::String name; juce::String subCat; };
    juce::Array<PItem> allPresets, currentList;
    juce::Array<FactoryItem> factoryAll, factoryCur;
    bool allMode = false;

    bool isFactory() const { return selCat >= 0 && selCat < categories.size() && categories[selCat] == "Factory"; }
    bool showsFactory() const { return isFactory() || allMode; }
    int  factoryRowCount() const { return factoryCur.size(); }

    // ---------------- お気に入り ----------------
    // 複数インスタンスが同時に書き込む可能性があるため、保存時に必ず
    // ファイルを読み直してマージする。単純な上書きだと他方の追加が消える。
    juce::File favFile() const { return rootDir.getChildFile("_favorites.txt"); }

    void loadFavorites()
    {
        favorites.clear();
        auto f = favFile();
        if (f.existsAsFile()) { favorites.addLines(f.loadFileAsString()); favorites.removeEmptyStrings(); }
    }

    void saveFavorites()
    {
        juce::StringArray latest;
        auto f = favFile();
        if (f.existsAsFile()) { latest.addLines(f.loadFileAsString()); latest.removeEmptyStrings(); }

        for (auto& rem : pendingRemovals) latest.removeString(rem);
        for (auto& fav : favorites) if (!latest.contains(fav)) latest.add(fav);

        rootDir.createDirectory();
        f.replaceWithText(latest.joinIntoString("\n"), false, false, "\n");

        favorites = latest;
        pendingRemovals.clear();
    }

    juce::String factoryFavId(int index) const { return "factory::" + juce::String(index); }
    bool isFactoryFavorite(int index) const { return favorites.contains(factoryFavId(index)); }

    void toggleFavorite(const juce::String& id, int row)
    {
        if (favorites.contains(id)) { favorites.removeString(id); pendingRemovals.add(id); }
        else                          favorites.add(id);

        saveFavorites();

        if (categories[selCat] == "Favorites") updateFiles();
        else                                    fileList.repaintRow(row);
    }

    // ---------------- 走査・絞り込み ----------------
    void scan()
    {
        allPresets.clear();
        if (rootDir.isDirectory())
            for (auto& f : rootDir.findChildFiles(juce::File::findFiles, true, "*.xml"))
            {
                juce::String sub = "Uncategorized";
                auto parent = f.getParentDirectory();
                if (parent != rootDir) sub = parent.getFileName();
                allPresets.add({ f, f.getFileNameWithoutExtension(), sub });
            }
        loadFavorites();
    }

    void updateSubCategories()
    {
        subCategories.clear();
        subCategories.add("All");

        const juce::String sc = categories[selCat];

        if (isFactory() || sc == "All" || sc == "Favorites")
            for (auto& it : factoryAll)
            {
                if (sc == "Favorites" && !isFactoryFavorite(it.index)) continue;
                if (!subCategories.contains(it.category)) subCategories.add(it.category);
            }

        if (!isFactory())
            for (auto& p : allPresets)
            {
                if (sc == "Favorites" && !favorites.contains(p.file.getFullPathName())) continue;
                if (!subCategories.contains(p.subCat)) subCategories.add(p.subCat);
            }

        selSub = 0;
        subList.updateContent();
        updateFiles();
    }

    void updateFiles()
    {
        currentList.clear();
        factoryCur.clear();

        const juce::String c = categories[selCat];
        allMode = (c == "All");
        const juce::String s = (selSub >= 0 && selSub < subCategories.size()) ? subCategories[selSub] : "All";
        const juce::String q = searchBox.getText().trim().toLowerCase();
        auto match = [&q](const juce::String& n) { return q.isEmpty() || n.toLowerCase().contains(q); };

        if (showsFactory() || c == "Favorites")
            for (auto& it : factoryAll)
            {
                if (c == "Favorites" && !isFactoryFavorite(it.index)) continue;
                if (s != "All" && it.category != s) continue;
                if (!match(it.name)) continue;
                factoryCur.add(it);
            }

        if (!isFactory())
            for (auto& p : allPresets)
            {
                if (c == "Favorites" && !favorites.contains(p.file.getFullPathName())) continue;
                if (s != "All" && p.subCat != s) continue;
                if (!match(p.name)) continue;
                currentList.add(p);
            }

        fileList.updateContent();
        fileList.repaint();
    }

    /** 現在のプリセットが絞り込み結果に含まれていれば、その行までスクロールする */
    void revealCurrent()
    {
        const int fc = factoryRowCount();
        int row = -1;

        if (currentFactoryIndex >= 0)
        {
            for (int i = 0; i < fc; ++i)
                if (factoryCur.getReference(i).index == currentFactoryIndex) { row = i; break; }
        }
        else if (currentFile != juce::File())
        {
            for (int i = 0; i < currentList.size(); ++i)
                if (currentList.getReference(i).file == currentFile) { row = fc + i; break; }
        }

        if (row >= 0) fileList.scrollToEnsureRowIsOnscreen(row);
        fileList.repaint();
    }

    // ------------------------------------------------------------------
    // pickRandomPreset
    // いま一覧に出ているものから 1 つ選んで読み込む。
    //
    //  ・カテゴリ / サブカテゴリ / 検索の絞り込みをそのまま尊重するので、
    //    「Ambient & Space の中だけでシャッフル」といった使い方ができる。
    //  ・Factory と User が混在していれば両方が対象になる。
    //  ・直前と同じものは避ける（1 件しかないときを除く）。
    // ------------------------------------------------------------------
    void pickRandomPreset()
    {
        const int fc = factoryRowCount();
        const int total = fc + currentList.size();
        if (total <= 0) return;

        // 直前と同じ行を引いたら 1 回だけ引き直す。
        // ループで回すと候補が 1 件のとき無限に回るため、試行は 2 回まで。
        auto currentRow = [this, fc]() -> int
        {
            if (currentFactoryIndex >= 0)
            {
                for (int i = 0; i < fc; ++i)
                    if (factoryCur.getReference(i).index == currentFactoryIndex) return i;
            }
            else if (currentFile != juce::File())
            {
                for (int i = 0; i < currentList.size(); ++i)
                    if (currentList.getReference(i).file == currentFile) return fc + i;
            }
            return -1;
        }();

        int row = rng.nextInt(total);
        if (total > 1 && row == currentRow)
            row = (row + 1 + rng.nextInt(total - 1)) % total;

        if (row < fc)
        {
            auto& fi = factoryCur.getReference(row);
            currentFactoryIndex = fi.index;
            currentFile = juce::File();
            if (onLoadFactory) onLoadFactory(fi.index);
        }
        else
        {
            auto& it = currentList.getReference(row - fc);
            currentFile = it.file;
            currentFactoryIndex = -1;
            if (onLoad) onLoad(it.file);
        }

        revealCurrent();
    }

    void doSave()
    {
        if (!onSave) return;
        juce::String name = nameBox.getText().trim();
        if (name.isEmpty()) name = "Preset";
        onSave(name, subBox.getText().trim());
        refresh();
    }

    void showItemMenu(juce::File file)
    {
        juce::PopupMenu m;
        m.addItem(1, "Delete \"" + file.getFileNameWithoutExtension() + "\"");
        m.showMenuAsync(juce::PopupMenu::Options(), [this, file](int result)
        {
            if (result != 1) return;

            juce::NativeMessageBox::showYesNoBox(juce::MessageBoxIconType::WarningIcon,
                "Delete Preset",
                "Delete \"" + file.getFileNameWithoutExtension() + "\" permanently?",
                nullptr,
                juce::ModalCallbackFunction::create([this, file](int yes)
                {
                    if (yes != 1) return;
                    const auto id = file.getFullPathName();
                    if (favorites.contains(id)) { favorites.removeString(id); saveFavorites(); }
                    if (currentFile == file) currentFile = juce::File();
                    file.deleteFile();
                    refresh();
                }));
        });
    }

    // ---------------- ListBox モデル ----------------
    static juce::String starFilled() { return juce::String::fromUTF8("\xE2\x98\x85"); }
    static juce::String starHollow() { return juce::String::fromUTF8("\xE2\x98\x86"); }

    struct CatM : juce::ListBoxModel
    {
        PresetBrowser* owner = nullptr;
        int getNumRows() override { return owner ? owner->categories.size() : 0; }
        void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool) override
        {
            if (owner == nullptr) return;
            const bool a = (r == owner->selCat);
            const auto activeBg   = QMColors::isLight ? QMColors::mint.withAlpha(0.24f) : QMColors::accentFilter.withAlpha(0.18f);
            const auto inactiveBg = QMColors::isLight ? QMColors::panel.darker(0.10f)   : juce::Colours::transparentBlack;
            g.fillAll(a ? activeBg : inactiveBg);
            g.setColour(a ? QMColors::text : QMColors::textDim);
            g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
            g.drawText(owner->categories[r], 12, 0, w - 20, h, juce::Justification::centredLeft);
        }
        void listBoxItemClicked(int r, const juce::MouseEvent&) override
        {
            if (owner != nullptr) { owner->selCat = r; owner->updateSubCategories(); }
        }
    } catModel;

    struct SubM : juce::ListBoxModel
    {
        PresetBrowser* owner = nullptr;
        int getNumRows() override { return owner ? owner->subCategories.size() : 0; }
        void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool) override
        {
            if (owner == nullptr) return;
            const bool a = (r == owner->selSub);
            const auto activeBg   = QMColors::isLight ? QMColors::mint.withAlpha(0.22f) : QMColors::accentFilter.withAlpha(0.14f);
            const auto inactiveBg = QMColors::isLight ? QMColors::panel.darker(0.05f)   : juce::Colours::transparentBlack;
            g.fillAll(a ? activeBg : inactiveBg);
            g.setColour(a ? QMColors::text : QMColors::textDim);
            g.setFont(juce::Font(juce::FontOptions(12.5f)));
            g.drawText(owner->subCategories[r], 12, 0, w - 20, h, juce::Justification::centredLeft);
        }
        void listBoxItemClicked(int r, const juce::MouseEvent&) override
        {
            if (owner != nullptr) { owner->selSub = r; owner->updateFiles(); }
        }
    } subModel;

    struct FileM : juce::ListBoxModel
    {
        PresetBrowser* owner = nullptr;

        int getNumRows() override
        {
            return owner ? owner->factoryRowCount() + owner->currentList.size() : 0;
        }

        void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool) override
        {
            if (owner == nullptr) return;
            const int fc = owner->factoryRowCount();

            auto drawStar = [&g, h](bool fav)
            {
                g.setColour(fav ? QMColors::peach : QMColors::textDim.withAlpha(QMColors::isLight ? 0.55f : 0.45f));
                g.setFont(juce::Font(juce::FontOptions(15.0f)));
                g.drawText(fav ? starFilled() : starHollow(), 6, 0, 20, h, juce::Justification::centred);
            };

            auto drawSelection = [&g, h](bool sel)
            {
                if (!sel) return;
                g.fillAll(QMColors::isLight ? QMColors::mint.withAlpha(0.24f) : QMColors::accentFilter.withAlpha(0.16f));
                g.setColour(QMColors::accentFilter);
                g.fillRect(0, 0, 3, h);
            };

            if (r < fc)   // ---- Factory 行 ----
            {
                auto& fi = owner->factoryCur.getReference(r);
                const bool sel = (fi.index == owner->currentFactoryIndex);
                drawSelection(sel);
                drawStar(owner->isFactoryFavorite(fi.index));

                g.setColour(sel ? QMColors::text : QMColors::textDim);
                g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
                g.drawText(fi.name + "    [" + fi.category + "]",
                           30, 0, w - 36, h, juce::Justification::centredLeft);
                return;
            }

            const int ui = r - fc;
            if (ui < 0 || ui >= owner->currentList.size()) return;

            auto& it = owner->currentList.getReference(ui);
            const bool sel = (it.file == owner->currentFile);
            drawSelection(sel);
            drawStar(owner->favorites.contains(it.file.getFullPathName()));

            g.setColour(sel ? QMColors::text : QMColors::textDim);
            g.setFont(juce::Font(juce::FontOptions(12.5f, sel ? juce::Font::bold : juce::Font::plain)));

            juce::String label = it.name;
            if (it.subCat.isNotEmpty() && it.subCat != "Uncategorized")
                label += "    [" + it.subCat + "]";

            g.drawText(label, 30, 0, w - 36, h, juce::Justification::centredLeft);
        }

        void listBoxItemClicked(int r, const juce::MouseEvent& e) override
        {
            if (owner == nullptr) return;
            const int fc = owner->factoryRowCount();

            if (r < fc)   // ---- Factory 行 ----
            {
                auto& fi = owner->factoryCur.getReference(r);

                if (e.x < 28)                       // ★ トグル
                {
                    owner->toggleFavorite(owner->factoryFavId(fi.index), r);
                }
                else                                // 1 クリックで即読込
                {
                    owner->currentFactoryIndex = fi.index;
                    owner->currentFile = juce::File();
                    if (owner->onLoadFactory) owner->onLoadFactory(fi.index);
                    owner->fileList.repaint();
                }
                return;
            }

            const int ui = r - fc;
            if (ui < 0 || ui >= owner->currentList.size()) return;
            auto& it = owner->currentList.getReference(ui);

            if (e.mods.isPopupMenu()) { owner->showItemMenu(it.file); return; }

            if (e.x < 28)
            {
                owner->toggleFavorite(it.file.getFullPathName(), r);
            }
            else
            {
                owner->currentFile = it.file;
                owner->currentFactoryIndex = -1;
                if (owner->onLoad) owner->onLoad(it.file);
                owner->fileList.repaint();
            }
        }
    } fileModel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBrowser)
};
