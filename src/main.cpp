#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr char const* LAUNCHER_ID = "menustudio-launcher";

    struct LayoutItem {
        CCMenuItem* node = nullptr;
        std::string key;
        CCPoint original = CCPoint{ 0.f, 0.f };
    };

    std::string pathForNode(CCNode* root, CCNode* node) {
        std::vector<unsigned> indexes;
        while (node && node != root) {
            auto* parent = node->getParent();
            if (!parent) return {};

            unsigned index = 0;
            bool found = false;
            for (auto child : CCArrayExt<CCNode*>(parent->getChildren())) {
                if (child == node) { found = true; break; }
                ++index;
            }
            if (!found) return {};
            indexes.push_back(index);
            node = parent;
        }
        if (node != root) return {};

        std::string result;
        for (auto it = indexes.rbegin(); it != indexes.rend(); ++it) {
            result += "/" + std::to_string(*it);
        }
        return result;
    }

    std::string itemKey(std::string const& scope, std::string const& path) {
        return "layout.v4." + scope + path;
    }

    void restorePositionsRecursive(CCNode* root, CCNode* node, std::string const& scope) {
        for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
            if (auto item = typeinfo_cast<CCMenuItem*>(child)) {
                if (item->getID() != LAUNCHER_ID) {
                    auto path = pathForNode(root, item);
                    if (!path.empty()) {
                        auto key = itemKey(scope, path);
                        // Store the original position exactly once. Never let a previously
                        // restored/moved position become the new default on the next menu load.
                        if (!Mod::get()->hasSavedValue(key + ".baseX")) {
                            Mod::get()->setSavedValue<float>(key + ".baseX", item->getPositionX());
                        }
                        if (!Mod::get()->hasSavedValue(key + ".baseY")) {
                            Mod::get()->setSavedValue<float>(key + ".baseY", item->getPositionY());
                        }
                        auto baseX = Mod::get()->getSavedValue<float>(key + ".baseX", item->getPositionX());
                        auto baseY = Mod::get()->getSavedValue<float>(key + ".baseY", item->getPositionY());

                        // A child-index path can point to a different button if another
                        // menu element is inserted. Only restore when this button's original
                        // position still matches the one recorded for this key.
                        auto sameBase = std::abs(item->getPositionX() - baseX) < 3.f &&
                                        std::abs(item->getPositionY() - baseY) < 3.f;
                        if (sameBase && Mod::get()->hasSavedValue(key + ".x") && Mod::get()->hasSavedValue(key + ".y")) {
                            auto x = Mod::get()->getSavedValue<float>(key + ".x", baseX);
                            auto y = Mod::get()->getSavedValue<float>(key + ".y", baseY);

                            // Ignore corrupt/off-screen coordinates instead of breaking the menu.
                            auto* parent = item->getParent();
                            if (parent) {
                                auto win = CCDirector::get()->getWinSize();
                                auto low = parent->convertToNodeSpace({ 12.f, 12.f });
                                auto high = parent->convertToNodeSpace({ win.width - 12.f, win.height - 12.f });
                                auto halfW = item->getContentSize().width * item->getAnchorPoint().x;
                                auto halfH = item->getContentSize().height * item->getAnchorPoint().y;
                                x = std::clamp(x, std::min(low.x, high.x) + halfW, std::max(low.x, high.x) - halfW);
                                y = std::clamp(y, std::min(low.y, high.y) + halfH, std::max(low.y, high.y) - halfH);
                            }
                            item->setPosition({ x, y });
                        }
                    }
                }
            }
            restorePositionsRecursive(root, child, scope);
        }
    }

    void collectItemsRecursive(CCNode* root, CCNode* node, std::string const& scope,
                               std::vector<LayoutItem>& output) {
        for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
            if (auto item = typeinfo_cast<CCMenuItem*>(child)) {
                if (item->getID() != LAUNCHER_ID) {
                    auto path = pathForNode(root, item);
                    if (!path.empty()) {
                        auto key = itemKey(scope, path);
                        LayoutItem entry;
                        entry.node = item;
                        entry.key = key;
                        entry.original = CCPoint(
                            Mod::get()->getSavedValue<float>(key + ".baseX", item->getPositionX()),
                            Mod::get()->getSavedValue<float>(key + ".baseY", item->getPositionY())
                        );
                        output.push_back(std::move(entry));
                    }
                }
            }
            collectItemsRecursive(root, child, scope, output);
        }
    }

    CCRect worldBounds(CCNode* node) {
        if (!node || !node->getParent()) return CCRectZero;
        auto bounds = node->boundingBox();
        auto* parent = node->getParent();
        auto p1 = parent->convertToWorldSpace(bounds.origin);
        auto p2 = parent->convertToWorldSpace({
            bounds.origin.x + bounds.size.width,
            bounds.origin.y + bounds.size.height
        });
        float left = std::min(p1.x, p2.x);
        float bottom = std::min(p1.y, p2.y);
        return CCRect(left, bottom, std::abs(p2.x - p1.x), std::abs(p2.y - p1.y));
    }

    CCNode* makeLabelButton(char const* caption, ccColor4B color, float width, float height) {
        auto* background = CCLayerColor::create(color, width, height);
        if (!background) return nullptr;
        auto* label = CCLabelBMFont::create(caption, "bigFont.fnt");
        if (label) {
            label->setScale(0.58f);
            label->setPosition({ width / 2.f, height / 2.f });
            background->addChild(label);
        }
        return background;
    }

    class MenuStudioEditor : public CCLayer {
        CCNode* m_target = nullptr;
        std::string m_scope;
        std::vector<LayoutItem> m_items;
        LayoutItem* m_dragged = nullptr;
        CCPoint m_dragOffset = CCPoint{ 0.f, 0.f };
        CCRect m_doneRect = CCRectZero;
        CCRect m_resetRect = CCRectZero;
        CCRect m_copyRect = CCRectZero;
        CCRect m_prevRect = CCRectZero;
        CCRect m_nextRect = CCRectZero;
        CCRect m_loadRect = CCRectZero;
        CCLabelBMFont* m_status = nullptr;
        CCLabelBMFont* m_snapshotStatus = nullptr;
        int m_snapshotCount = 0;
        int m_selectedSnapshot = 0;

        void persistData() {
            auto result = Mod::get()->saveData();
            if (!result) {
                log::error("Menu Studio: failed to write layout data: {}", result.unwrapErr());
                setStatus("SAVE FAILED  //  CHECK GEODE LOG");
            }
        }

        void saveItem(LayoutItem const& item) {
            if (!item.node) return;
            Mod::get()->setSavedValue<float>(item.key + ".x", item.node->getPositionX());
            Mod::get()->setSavedValue<float>(item.key + ".y", item.node->getPositionY());
        }

        void saveSnapshot() {
            ++m_snapshotCount;
            auto prefix = "snapshots." + m_scope + "." + std::to_string(m_snapshotCount) + ".";
            for (auto const& item : m_items) {
                if (!item.node) continue;
                Mod::get()->setSavedValue<float>(prefix + item.key + ".x", item.node->getPositionX());
                Mod::get()->setSavedValue<float>(prefix + item.key + ".y", item.node->getPositionY());
            }
            Mod::get()->setSavedValue<int>("snapshots." + m_scope + ".count", m_snapshotCount);
            m_selectedSnapshot = m_snapshotCount;
            persistData();
            updateSnapshotStatus();
        }

        void updateSnapshotStatus() {
            if (!m_snapshotStatus) return;
            auto label = "SAVED LAYOUTS: " + std::to_string(m_snapshotCount) + "  //  SELECTED: " +
                (m_selectedSnapshot > 0 ? std::to_string(m_selectedSnapshot) : std::string("NONE"));
            m_snapshotStatus->setString(label.c_str());
        }

        void loadSnapshot() {
            if (m_selectedSnapshot < 1 || m_selectedSnapshot > m_snapshotCount) {
                setStatus("NO SAVED LAYOUT SELECTED");
                return;
            }
            auto prefix = "snapshots." + m_scope + "." + std::to_string(m_selectedSnapshot) + ".";
            for (auto& item : m_items) {
                if (!item.node) continue;
                auto xKey = prefix + item.key + ".x";
                auto yKey = prefix + item.key + ".y";
                if (Mod::get()->hasSavedValue(xKey) && Mod::get()->hasSavedValue(yKey)) {
                    auto x = Mod::get()->getSavedValue<float>(xKey, item.node->getPositionX());
                    auto y = Mod::get()->getSavedValue<float>(yKey, item.node->getPositionY());
                    item.node->setPosition({ x, y });
                    saveItem(item);
                }
            }
            persistData();
            setStatus("SAVED LAYOUT LOADED");
        }

        void saveAll() {
            for (auto const& item : m_items) saveItem(item);
            saveSnapshot();
            persistData();
        }

        void resetAll() {
            for (auto& item : m_items) {
                if (!item.node) continue;
                item.node->setPosition(item.original);
                saveItem(item);
            }
            persistData();
            if (m_status) m_status->setString("DEFAULT POSITIONS RESTORED");
        }

        void finish() {
            saveAll();
            this->removeFromParentAndCleanup(true);
        }

        void setStatus(char const* value) {
            if (m_status) m_status->setString(value);
        }

    public:
        static MenuStudioEditor* create(CCNode* target, std::string scope) {
            auto* ret = new MenuStudioEditor();
            if (ret && ret->initWithTarget(target, std::move(scope))) {
                ret->autorelease();
                return ret;
            }
            CC_SAFE_DELETE(ret);
            return nullptr;
        }

        bool initWithTarget(CCNode* target, std::string scope) {
            if (!CCLayer::init() || !target) return false;
            m_target = target;
            m_scope = std::move(scope);

            auto win = CCDirector::get()->getWinSize();
            collectItemsRecursive(m_target, m_target, m_scope, m_items);

            auto* dim = CCLayerColor::create({ 0, 0, 0, 95 }, win.width, win.height);
            if (dim) this->addChild(dim, -10);

            auto* top = CCLayerColor::create({ 8, 23, 46, 245 }, win.width, 62.f);
            if (top) {
                top->setPosition({ 0.f, win.height - 62.f });
                this->addChild(top, 10);
            }

            auto* title = CCLabelBMFont::create("MENU STUDIO  //  DRAG BUTTONS", "bigFont.fnt");
            if (title) {
                title->setScale(0.48f);
                title->setAnchorPoint({ 0.f, 0.5f });
                title->setPosition({ 22.f, win.height - 23.f });
                this->addChild(title, 11);
            }

            m_status = CCLabelBMFont::create("MOVE ANY BUTTON WITH YOUR MOUSE", "chatFont.fnt");
            if (m_status) {
                m_status->setScale(0.55f);
                m_status->setAnchorPoint({ 0.f, 0.5f });
                m_status->setPosition({ 24.f, win.height - 46.f });
                this->addChild(m_status, 11);
            }

            m_doneRect = CCRect(win.width - 132.f, win.height - 54.f, 112.f, 42.f);
            m_resetRect = CCRect(win.width - 258.f, win.height - 54.f, 112.f, 42.f);
            m_copyRect = CCRect(22.f, 20.f, 92.f, 36.f);
            m_prevRect = CCRect(122.f, 20.f, 42.f, 36.f);
            m_nextRect = CCRect(170.f, 20.f, 42.f, 36.f);
            m_loadRect = CCRect(218.f, 20.f, 92.f, 36.f);
            m_snapshotCount = Mod::get()->getSavedValue<int>("snapshots." + m_scope + ".count", 0);
            m_selectedSnapshot = m_snapshotCount;

            auto* reset = makeLabelButton("RESET", { 105, 68, 30, 255 }, 112.f, 42.f);
            if (reset) {
                reset->setPosition(m_resetRect.origin);
                this->addChild(reset, 11);
            }

            auto* section = CCLabelBMFont::create("SAVED LAYOUTS  //  SELECT A COPY AND LOAD IT", "chatFont.fnt");
            if (section) {
                section->setScale(0.48f);
                section->setAnchorPoint({ 0.f, 0.5f });
                section->setPosition({ 22.f, 72.f });
                this->addChild(section, 11);
            }
            m_snapshotStatus = CCLabelBMFont::create("", "chatFont.fnt");
            if (m_snapshotStatus) {
                m_snapshotStatus->setScale(0.48f);
                m_snapshotStatus->setAnchorPoint({ 0.f, 0.5f });
                m_snapshotStatus->setPosition({ 22.f, 56.f });
                this->addChild(m_snapshotStatus, 11);
            }
            updateSnapshotStatus();

            auto* copy = makeLabelButton("SAVE COPY", { 32, 91, 145, 255 }, 92.f, 36.f);
            if (copy) { copy->setPosition(m_copyRect.origin); this->addChild(copy, 11); }
            auto* prev = makeLabelButton("<", { 55, 65, 92, 255 }, 42.f, 36.f);
            if (prev) { prev->setPosition(m_prevRect.origin); this->addChild(prev, 11); }
            auto* next = makeLabelButton(">", { 55, 65, 92, 255 }, 42.f, 36.f);
            if (next) { next->setPosition(m_nextRect.origin); this->addChild(next, 11); }
            auto* load = makeLabelButton("LOAD", { 20, 135, 82, 255 }, 92.f, 36.f);
            if (load) { load->setPosition(m_loadRect.origin); this->addChild(load, 11); }

            auto* done = makeLabelButton("SAVE & EXIT", { 20, 135, 82, 255 }, 112.f, 42.f);
            if (done) {
                done->setPosition(m_doneRect.origin);
                this->addChild(done, 11);
            }
            return true;
        }

        void onEnter() override {
            CCLayer::onEnter();
            CCTouchDispatcher::get()->addTargetedDelegate(this, -500, true);
        }

        void onExit() override {
            CCTouchDispatcher::get()->removeDelegate(this);
            CCLayer::onExit();
        }

        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            auto world = touch->getLocation();
            auto local = this->convertToNodeSpace(world);
            if (m_doneRect.containsPoint(local)) {
                finish();
                return true;
            }
            if (m_resetRect.containsPoint(local)) {
                resetAll();
                return true;
            }
            if (m_copyRect.containsPoint(local)) {
                for (auto const& item : m_items) saveItem(item);
                saveSnapshot();
                setStatus("NEW LAYOUT COPY SAVED");
                return true;
            }
            if (m_prevRect.containsPoint(local)) {
                if (m_snapshotCount > 0) m_selectedSnapshot = std::max(1, m_selectedSnapshot - 1);
                updateSnapshotStatus();
                return true;
            }
            if (m_nextRect.containsPoint(local)) {
                if (m_snapshotCount > 0) m_selectedSnapshot = std::min(m_snapshotCount, m_selectedSnapshot + 1);
                updateSnapshotStatus();
                return true;
            }
            if (m_loadRect.containsPoint(local)) {
                loadSnapshot();
                return true;
            }

            m_dragged = nullptr;
            for (auto it = m_items.rbegin(); it != m_items.rend(); ++it) {
                if (!it->node || !it->node->isVisible()) continue;
                if (worldBounds(it->node).containsPoint(world)) {
                    m_dragged = &*it;
                    auto parentPoint = it->node->getParent()->convertToNodeSpace(world);
                    m_dragOffset = CCPoint(
                        it->node->getPositionX() - parentPoint.x,
                        it->node->getPositionY() - parentPoint.y
                    );
                    setStatus("DRAGGING BUTTON  //  RELEASE TO PLACE");
                    break;
                }
            }
            return true;
        }

        void ccTouchMoved(CCTouch* touch, CCEvent*) override {
            if (!m_dragged || !m_dragged->node || !m_dragged->node->getParent()) return;
            auto parentPoint = m_dragged->node->getParent()->convertToNodeSpace(touch->getLocation());
            m_dragged->node->setPosition({
                parentPoint.x + m_dragOffset.x,
                parentPoint.y + m_dragOffset.y
            });
        }

        void ccTouchEnded(CCTouch*, CCEvent*) override {
            if (m_dragged) {
                saveItem(*m_dragged);
                persistData();
                m_dragged = nullptr;
                setStatus("POSITION SAVED TO DISK");
            }
        }

        void ccTouchCancelled(CCTouch*, CCEvent*) override {
            if (m_dragged) {
                saveItem(*m_dragged);
                persistData();
                m_dragged = nullptr;
                setStatus("POSITION SAVED TO DISK");
            }
        }
    };

    void addLauncher(CCNode* root, std::string scope, CCPoint position) {
        if (!root || root->getChildByID("menustudio-launcher-menu"_spr)) return;
        restorePositionsRecursive(root, root, scope);

        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->setPosition({ 0.f, 0.f });
        menu->setID("menustudio-launcher-menu"_spr);

        // Use a native Geometry Dash icon instead of a large custom text button.
        auto* icon = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        if (!icon) {
            log::error("Menu Studio: could not load the native options button sprite");
            return;
        }
        icon->setScale(0.42f);

        auto* item = CCMenuItemExt::createSpriteExtra(
            icon,
            [root, scope](CCMenuItemSpriteExtra*) {
                auto* editor = MenuStudioEditor::create(root, scope);
                if (editor) root->addChild(editor, 100000);
            }
        );
        if (!item) return;
        item->setID(LAUNCHER_ID);
        item->setPosition(position);
        menu->addChild(item);
        root->addChild(menu, 99999);
    }
}

class $modify(MenuStudioMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        auto win = CCDirector::get()->getWinSize();
        // Place the compact editor icon beside the central Play control.
        addLauncher(this, "main", { win.width - 38.f, win.height - 38.f });
        return true;
    }
};

class $modify(MenuStudioPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // Keep it small and beside the pause menu controls.
        auto win = CCDirector::get()->getWinSize();
        addLauncher(this, "pause", { win.width - 38.f, win.height - 38.f });
    }
};

$on_mod(Loaded) {
    log::info("Menu Studio loaded for Geometry Dash 2.2091.");
}
