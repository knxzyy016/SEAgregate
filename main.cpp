////////////////////////////////////////////////////////////
//  SeaGregate - A Waste Segregation Ocean Cleanup Game
//  Built with C++ and SFML
//  All source code in a single main.cpp
////////////////////////////////////////////////////////////

#include <SFML/Graphics.hpp>
#include <SFML/Window.hpp>
#include <SFML/System.hpp>
#include <iostream>
#include <vector>
#include <string>
#include <cstdlib>
#include <ctime>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cmath>
#include <map>

////////////////////////////////////////////////////////////
// CONSTANTS
////////////////////////////////////////////////////////////

const int WINDOW_WIDTH  = 1920;
const int WINDOW_HEIGHT = 1080;

// Trash types
enum class TrashType { BIODEGRADABLE, NON_BIODEGRADABLE, RECYCLABLE, HAZARDOUS, NONE };

// Bag types (same labels as TrashType)
enum class BagType { BIODEGRADABLE, NON_BIODEGRADABLE, RECYCLABLE, HAZARDOUS };

// Game states
enum class GameState { MAIN_MENU, LEVEL_SELECT, PLAYING, GAME_OVER, WIN };

// Level / body of water
enum class LevelType { LAKE, RIVER, OCEAN };

////////////////////////////////////////////////////////////
// DAMAGE TABLE  (misplaced trash -> wrong bag -> % damage)
////////////////////////////////////////////////////////////
// Index: [TrashType][BagType]  (0=BIO,1=NON,2=REC,3=HAZ)
// Diagonal = correct placement => 0 damage
float DAMAGE_TABLE[4][4] = {
    // BIO bag  NON bag  REC bag  HAZ bag    <- bag
    {  0.0f,   15.0f,  30.0f,  10.0f },  // Biodegradable trash
    { 35.0f,    0.0f,  20.0f,  15.0f },  // Non-biodegradable trash
    { 25.0f,   10.0f,   0.0f,  30.0f },  // Recyclable trash
    { 50.0f,   40.0f,  45.0f,   0.0f },  // Hazardous trash
};

////////////////////////////////////////////////////////////
// LEVEL CONFIGURATIONS
////////////////////////////////////////////////////////////
struct LevelConfig {
    LevelType   type;
    std::string name;
    int         gridCols;
    int         gridRows;
    float       contaminationTime; // seconds before game over
    float       trashDensity;      // 0.0-1.0 fraction of cells filled
    sf::Color   waterColorClean;
    sf::Color   waterColorDirty;
};

LevelConfig LEVELS[3] = {
    { LevelType::LAKE,  "Lake", 12,  8, 120.0f, 0.55f,
      sf::Color(100, 200, 230, 255), sf::Color( 50,  70,  60, 255) },
    { LevelType::RIVER, "River",14, 10,  90.0f, 0.65f,
      sf::Color( 80, 170, 210, 255), sf::Color( 40,  60,  50, 255) },
    { LevelType::OCEAN, "Ocean",16, 13,  60.0f, 0.80f,
      sf::Color( 30, 120, 190, 255), sf::Color( 20,  35,  45, 255) },
};

////////////////////////////////////////////////////////////
// HELPER: color lerp
////////////////////////////////////////////////////////////
sf::Color lerpColor(sf::Color a, sf::Color b, float t) {
    t = std::max(0.f, std::min(1.f, t));
    return sf::Color(
        (uint8_t)(a.r + (b.r - a.r) * t),
        (uint8_t)(a.g + (b.g - a.g) * t),
        (uint8_t)(a.b + (b.b - a.b) * t),
        255
    );
}

////////////////////////////////////////////////////////////
// HELPER: center text in a rectangle
////////////////////////////////////////////////////////////
void centerText(sf::Text& text, float x, float y, float w, float h) {
    sf::FloatRect bounds = text.getLocalBounds();
    text.setOrigin({bounds.position.x + bounds.size.x / 2.f,
                   bounds.position.y  + bounds.size.y / 2.f});
    text.setPosition({x + w / 2.f, y + h / 2.f});
}

////////////////////////////////////////////////////////////
// TRASH CELL
////////////////////////////////////////////////////////////
struct TrashCell {
    TrashType type   = TrashType::NONE;
    bool      active = false;
};

////////////////////////////////////////////////////////////
// TRASH BAG
////////////////////////////////////////////////////////////
struct TrashBag {
    BagType     type;
    float       health = 100.0f;   // 0-100 %
    bool        destroyed = false;
    int         itemsCollected = 0;

    std::string name() const {
        switch(type) {
            case BagType::BIODEGRADABLE:     return "Biodegradable";
            case BagType::NON_BIODEGRADABLE: return "Non-Biodegradable";
            case BagType::RECYCLABLE:        return "Recyclable";
            case BagType::HAZARDOUS:         return "Hazardous";
        }
        return "";
    }

    sf::Color color() const {
        switch(type) {
            case BagType::BIODEGRADABLE:     return sf::Color( 80, 180,  80);
            case BagType::NON_BIODEGRADABLE: return sf::Color(200, 100,  50);
            case BagType::RECYCLABLE:        return sf::Color( 50, 150, 220);
            case BagType::HAZARDOUS:         return sf::Color(220, 200,  30);
        }
        return sf::Color::White;
    }

    // Apply a trash item; returns damage dealt (0 if correct)
    float placeTrash(TrashType trash) {
        if (destroyed) return 0.f;
        int ti = (int)trash;
        int bi = (int)type;
        float dmg = DAMAGE_TABLE[ti][bi];
        if (dmg > 0) {
            health -= dmg;
            if (health <= 0) { health = 0; destroyed = true; }
        } else {
            itemsCollected++;
        }
        return dmg;
    }
};

////////////////////////////////////////////////////////////
// NOTIFICATION MESSAGE (small pop-up text)
////////////////////////////////////////////////////////////
struct Notification {
    std::string text;
    sf::Vector2f pos;
    float        lifetime = 1.5f;
    float        elapsed  = 0.f;
    sf::Color    color;
};

////////////////////////////////////////////////////////////
// GAME CLASS
////////////////////////////////////////////////////////////
class SeaGregate {
public:
    SeaGregate() : window(sf::VideoMode({(unsigned)WINDOW_WIDTH, (unsigned)WINDOW_HEIGHT}), "SeaGregate",
                          sf::Style::Titlebar | sf::Style::Close) {
        window.setFramerateLimit(60);
        std::srand((unsigned)std::time(nullptr));
        loadFonts();
        state = GameState::MAIN_MENU;
    }

    void run() {
        sf::Clock clock;
        while (window.isOpen()) {
            float dt = clock.restart().asSeconds();
            handleEvents();
            update(dt);
            render();
        }
    }

private:
    sf::RenderWindow window;
    sf::Font         fontMain;
    sf::Font         fontMono;
    bool             fontLoaded = false;

    GameState   state;
    LevelType   selectedLevel = LevelType::LAKE;

    // Grid
    int gridCols = 0, gridRows = 0;
    std::vector<std::vector<TrashCell>> grid;

    // Bags
    TrashBag bags[4];

    // Selected bag index (0-3)
    int selectedBagIdx = 0;

    // Selected cell
    int selCellCol = -1, selCellRow = -1;

    // Contamination timer
    float contaminationTimer = 0.f;
    float maxContamTime      = 0.f;

    // Cleanliness 0.0 (dirty) to 1.0 (clean)
    float cleanliness = 0.0f;
    int   totalTrash  = 0;
    int   removedTrash = 0;

    // Notifications
    std::vector<Notification> notifications;

    // Wave animation
    float waveTime = 0.f;

    // Game over / win reason
    std::string endMessage;

    // Scroll offset for grid (for larger grids)
    float gridScrollY = 0.f;

    // UI layout constants for 1920×1080 landscape
    static constexpr float UI_PADDING     = 20.f;
    static constexpr float HEADER_H       = 130.f;   // top bar height
    static constexpr float BAG_PANEL_W    = 480.f;   // right-side bag panel width
    static constexpr float BAG_PANEL_H    = 320.f;   // kept for compat
    static constexpr float TIMER_H        = 50.f;
    static constexpr float CELL_SIZE_BASE = 80.f;

    ////////////////////////////////////////////////////////////
    // FONT LOADING
    ////////////////////////////////////////////////////////////
    void loadFonts() {
        // Try common system font paths
        std::vector<std::string> paths = {
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf",
            "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
            "/System/Library/Fonts/Helvetica.ttc",
            "C:/Windows/Fonts/arial.ttf",
        };
        for (auto& p : paths) {
            if (fontMain.openFromFile(p)) { fontLoaded = true; break; }
        }
        fontMono = fontMain; // use same font for mono
    }

    sf::Text makeText(const std::string& str, unsigned size,
                      sf::Color color = sf::Color::White,
                      bool bold = false) {
        sf::Text t(fontMain, str, size);
        t.setFillColor(color);
        if (bold) t.setStyle(sf::Text::Style::Bold);
        return t;
    }

    ////////////////////////////////////////////////////////////
    // INIT / LEVEL SETUP
    ////////////////////////////////////////////////////////////
    void initLevel(LevelType lt) {
        const LevelConfig& cfg = LEVELS[(int)lt];
        gridCols = cfg.gridCols;
        gridRows = cfg.gridRows;
        maxContamTime = cfg.contaminationTime;
        contaminationTimer = 0.f;
        removedTrash = 0;
        totalTrash   = 0;
        waveTime     = 0.f;
        gridScrollY  = 0.f;
        notifications.clear();
        selCellCol = selCellRow = -1;
        selectedBagIdx = 0;

        // Init bags
        for (int i = 0; i < 4; i++) {
            bags[i].type         = (BagType)i;
            bags[i].health       = 100.f;
            bags[i].destroyed    = false;
            bags[i].itemsCollected = 0;
        }

        // Build grid
        grid.assign(gridRows, std::vector<TrashCell>(gridCols));
        TrashType types[4] = {
            TrashType::BIODEGRADABLE, TrashType::NON_BIODEGRADABLE,
            TrashType::RECYCLABLE,    TrashType::HAZARDOUS
        };
        for (int r = 0; r < gridRows; r++) {
            for (int c = 0; c < gridCols; c++) {
                if ((float)std::rand() / RAND_MAX < cfg.trashDensity) {
                    grid[r][c].type   = types[std::rand() % 4];
                    grid[r][c].active = true;
                    totalTrash++;
                }
            }
        }

        cleanliness = 0.f;
        if (totalTrash == 0) totalTrash = 1;

        state = GameState::PLAYING;
    }

    ////////////////////////////////////////////////////////////
    // EVENTS
    ////////////////////////////////////////////////////////////
    void handleEvents() {
        while (const auto ev = window.pollEvent()) {
            if (ev->is<sf::Event::Closed>())
                window.close();

            if (const auto* e = ev->getIf<sf::Event::MouseButtonPressed>()) {
                if (e->button == sf::Mouse::Button::Left) {
                    sf::Vector2f mp((float)e->position.x,
                                    (float)e->position.y);
                    handleClick(mp);
                }
            }

            // Mouse wheel scroll disabled — grid fits on screen

            if (const auto* e = ev->getIf<sf::Event::KeyPressed>()) {
                if (state == GameState::PLAYING) {
                    // Keyboard shortcuts 1-4 to select bags
                    if (e->code >= sf::Keyboard::Key::Num1 &&
                        e->code <= sf::Keyboard::Key::Num4) {
                        int idx = (int)e->code - (int)sf::Keyboard::Key::Num1;
                        if (!bags[idx].destroyed) selectedBagIdx = idx;
                    }
                    // Enter/Space to place selected cell
                    if (e->code == sf::Keyboard::Key::Enter ||
                        e->code == sf::Keyboard::Key::Space) {
                        if (selCellCol >= 0 && selCellRow >= 0)
                            placeTrashFromCell(selCellRow, selCellCol);
                    }
                }
            }
        }
    }

    void handleClick(sf::Vector2f mp) {
        switch (state) {
            case GameState::MAIN_MENU:  handleMenuClick(mp);     break;
            case GameState::LEVEL_SELECT: handleLevelClick(mp);  break;
            case GameState::PLAYING:    handleGameClick(mp);     break;
            case GameState::GAME_OVER:
            case GameState::WIN:        state = GameState::MAIN_MENU; break;
        }
    }

    void handleMenuClick(sf::Vector2f mp) {
        // Play button region
        float bw = 500.f, bh = 110.f;
        float bx = (WINDOW_WIDTH - bw) / 2.f;
        float by = WINDOW_HEIGHT * 0.52f;
        if (sf::FloatRect({bx, by}, {bw, bh}).contains(mp))
            state = GameState::LEVEL_SELECT;
    }

    void handleLevelClick(sf::Vector2f mp) {
        // Three level cards
        float cardW = 280.f, cardH = 380.f;
        float spacing = 40.f;
        float totalW = 3 * cardW + 2 * spacing;
        float startX = (WINDOW_WIDTH - totalW) / 2.f;
        float cardY  = WINDOW_HEIGHT * 0.35f;

        for (int i = 0; i < 3; i++) {
            float cx = startX + i * (cardW + spacing);
            if (sf::FloatRect({cx, cardY}, {cardW, cardH}).contains(mp)) {
                initLevel((LevelType)i);
                return;
            }
        }
        // Back button
        if (sf::FloatRect({40, 40}, {160, 80}).contains(mp))
            state = GameState::MAIN_MENU;
    }

    void handleGameClick(sf::Vector2f mp) {
        // Exit button (top-right corner)
        float exitX = WINDOW_WIDTH - 100.f - UI_PADDING;
        float exitY = 80.f;
        if (sf::FloatRect({exitX, exitY}, {100.f, 32.f}).contains(mp)) {
            state = GameState::MAIN_MENU;
            return;
        }

        // Check bag panel clicks (RIGHT side panel)
        float panelX = WINDOW_WIDTH - BAG_PANEL_W - UI_PADDING;
        if (mp.x >= panelX) {
            float bh = (WINDOW_HEIGHT - HEADER_H - 5 * UI_PADDING) / 4.f;
            for (int i = 0; i < 4; i++) {
                float by = HEADER_H + UI_PADDING + i * (bh + UI_PADDING);
                if (sf::FloatRect({panelX, by}, {BAG_PANEL_W, bh}).contains(mp)) {
                    if (!bags[i].destroyed) {
                        selectedBagIdx = i;
                        if (selCellCol >= 0 && selCellRow >= 0)
                            placeTrashFromCell(selCellRow, selCellCol);
                    }
                    return;
                }
            }
            return;
        }

        // Check grid clicks  -- use getCellSize() to match drawing exactly
        sf::FloatRect gridArea = getGridArea();
        float cs = getCellSize();
        if (gridArea.contains(mp)) {
            float relX = mp.x - gridArea.position.x;
            float relY = mp.y - gridArea.position.y + gridScrollY;
            int col = (int)(relX / cs);
            int row = (int)(relY / cs);
            if (row >= 0 && row < gridRows && col >= 0 && col < gridCols) {
                if (grid[row][col].active) {
                    // First tap = select, second tap on same = place
                    if (selCellCol == col && selCellRow == row) {
                        placeTrashFromCell(row, col);
                    } else {
                        selCellCol = col;
                        selCellRow = row;
                    }
                } else {
                    selCellCol = selCellRow = -1;
                }
            }
        }
    }

    ////////////////////////////////////////////////////////////
    // GRID AREA
    ////////////////////////////////////////////////////////////
    sf::FloatRect getGridArea() const {
        float top    = HEADER_H + TIMER_H + 10.f;
        float bottom = WINDOW_HEIGHT - UI_PADDING;
        float height = bottom - top;
        float left   = UI_PADDING;
        float width  = WINDOW_WIDTH - BAG_PANEL_W - 3 * UI_PADDING;
        return sf::FloatRect({left, top}, {width, height});
    }

    float getCellSize() const {
        sf::FloatRect ga = getGridArea();
        float cw = ga.size.x / gridCols;
        float ch = ga.size.y / gridRows;
        return std::min(cw, ch);  // fit entire grid on screen, no scrolling
    }

    float totalGridHeight() const {
        return getCellSize() * gridRows;
    }

    void clampScroll() {
        sf::FloatRect ga = getGridArea();
        float maxScroll = std::max(0.f, totalGridHeight() - ga.size.y);
        gridScrollY = std::max(0.f, std::min(gridScrollY, maxScroll));
    }

    ////////////////////////////////////////////////////////////
    // GAME LOGIC
    ////////////////////////////////////////////////////////////
    void placeTrashFromCell(int row, int col) {
        if (row < 0 || row >= gridRows || col < 0 || col >= gridCols) return;
        if (!grid[row][col].active) return;

        TrashType trash = grid[row][col].type;
        float dmg = bags[selectedBagIdx].placeTrash(trash);

        sf::FloatRect ga = getGridArea();
        float cs = getCellSize();
        float cx = ga.position.x + col * cs + cs / 2.f;
        float cy = ga.position.y  + row * cs + cs / 2.f ;

        // Always remove cell and count it — item is taken regardless of bag choice
        grid[row][col].active = false;
        selCellCol = selCellRow = -1;
        removedTrash++;
        cleanliness = (float)removedTrash / totalTrash;

        if (dmg > 0) {
            // Wrong bag — show penalty and check loss
            std::ostringstream ss;
            ss << "-" << (int)dmg << "% HP!";
            addNotification(ss.str(), {cx, cy}, sf::Color(255, 80, 80));
            checkLoseCondition();
        } else {
            // Correct bag
            addNotification("+1 Correct!", {cx, cy}, sf::Color(80, 255, 120));
        }
        checkWinCondition();
    }

    void checkWinCondition() {
        if (removedTrash >= totalTrash) {
            endMessage = "You cleaned the " + LEVELS[(int)selectedLevel].name + "!\nMarine life is saved!";
            state = GameState::WIN;
        }
    }

    void checkLoseCondition() {
        // Check if all bags are destroyed
        bool allDead = true;
        for (auto& b : bags) if (!b.destroyed) { allDead = false; break; }
        if (allDead) {
            endMessage = "All trash bags destroyed!\nImproper segregation ruined the ecosystem.";
            state = GameState::GAME_OVER;
        }
    }

    void addNotification(const std::string& text, sf::Vector2f pos, sf::Color color) {
        notifications.push_back({text, pos, 1.8f, 0.f, color});
    }

    ////////////////////////////////////////////////////////////
    // UPDATE
    ////////////////////////////////////////////////////////////
    void update(float dt) {
        waveTime += dt;

        if (state == GameState::PLAYING) {
            contaminationTimer += dt;
            if (contaminationTimer >= maxContamTime) {
                endMessage = "The " + LEVELS[(int)selectedLevel].name +
                             " is fully contaminated!\nMarine life has perished.";
                state = GameState::GAME_OVER;
            }

            // Update notifications
            for (auto& n : notifications) n.elapsed += dt;
            notifications.erase(std::remove_if(notifications.begin(), notifications.end(),
                [](const Notification& n){ return n.elapsed >= n.lifetime; }),
                notifications.end());
        }
    }

    ////////////////////////////////////////////////////////////
    // RENDER
    ////////////////////////////////////////////////////////////
    void render() {
        window.clear(sf::Color(15, 20, 30));
        switch (state) {
            case GameState::MAIN_MENU:    drawMainMenu();    break;
            case GameState::LEVEL_SELECT: drawLevelSelect(); break;
            case GameState::PLAYING:      drawGame();        break;
            case GameState::GAME_OVER:    drawEndScreen(false); break;
            case GameState::WIN:          drawEndScreen(true);  break;
        }
        window.display();
    }

    ////////////////////////////////////////////////////////////
    // DRAW HELPERS
    ////////////////////////////////////////////////////////////
    void drawRoundRect(float x, float y, float w, float h,
                       float radius, sf::Color fill,
                       sf::Color outline = sf::Color::Transparent,
                       float outlineThick = 0.f) {
        // Approximate with a rectangle + circles at corners
        sf::RectangleShape mid(sf::Vector2f(w, h - 2 * radius));
        mid.setPosition({x, y + radius});
        mid.setFillColor(fill);
        window.draw(mid);

        sf::RectangleShape top2(sf::Vector2f(w - 2 * radius, h));
        top2.setPosition({x + radius, y});
        top2.setFillColor(fill);
        window.draw(top2);

        // Corner circles
        sf::CircleShape c(radius);
        c.setFillColor(fill);
        float corners[4][2] = {{x,y},{x+w-2*radius,y},{x,y+h-2*radius},{x+w-2*radius,y+h-2*radius}};
        for (auto& cp : corners) { c.setPosition({cp[0], cp[1]}); window.draw(c); }

        if (outlineThick > 0.f && outline != sf::Color::Transparent) {
            sf::RectangleShape ol(sf::Vector2f(w, h));
            ol.setPosition({x, y});
            ol.setFillColor(sf::Color::Transparent);
            ol.setOutlineColor(outline);
            ol.setOutlineThickness(outlineThick);
            window.draw(ol);
        }
    }

    void drawWaterBackground(sf::Color baseColor, float dirtyFactor = 0.f) {
        // Blend between clean and dirty
        sf::Color dirty(20, 30, 25, 255);
        sf::Color water = lerpColor(baseColor, dirty, dirtyFactor);

        sf::RectangleShape bg(sf::Vector2f(WINDOW_WIDTH, WINDOW_HEIGHT));
        bg.setFillColor(sf::Color(15, 20, 30));
        window.draw(bg);

        // Draw animated wave layers
        for (int layer = 0; layer < 3; layer++) {
            float alpha = 40.f + layer * 20.f;
            float speed = 0.5f + layer * 0.3f;
            float amp   = 18.f - layer * 4.f;
            float yBase = WINDOW_HEIGHT * (0.2f + layer * 0.15f);

            sf::VertexArray wave(sf::PrimitiveType::TriangleStrip);
            int steps = 80;
            for (int i = 0; i <= steps; i++) {
                float px = (float)i / steps * WINDOW_WIDTH;
                float waveY = yBase + std::sin(px * 0.008f + waveTime * speed) * amp;
                sf::Color wc = water;
                wc.a = (uint8_t)alpha;

                wave.append(sf::Vertex{sf::Vector2f{px, waveY}, wc});
                wave.append(sf::Vertex{sf::Vector2f{px, (float)WINDOW_HEIGHT}, wc});
            }
            window.draw(wave);
        }
    }

    ////////////////////////////////////////////////////////////
    // MAIN MENU
    ////////////////////////////////////////////////////////////
    void drawMainMenu() {
        drawWaterBackground(sf::Color(30, 100, 180));

        // Title
        {
            auto t = makeText("SEA", 130, sf::Color(80, 220, 255), true);
            t.setPosition({120, 200});
            window.draw(t);

            auto t2 = makeText("GREGATE", 130, sf::Color(255, 255, 255), true);
            t2.setPosition({340, 200});
            window.draw(t2);
        }

        {
            auto sub = makeText("Clean the oceans. Save marine life.", 40,
                                sf::Color(180, 230, 255));
            sf::FloatRect b = sub.getLocalBounds();
            sub.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, 380});
            window.draw(sub);
        }

        // Fish decorative emojis (text)
        {
            std::vector<std::pair<std::string,sf::Vector2f>> deco = {
                {"~", {100, 620}}, {"~", {900, 780}},
                {"~", {200, 900}}, {"~", {750, 500}},
            };
            for (auto& d : deco) {
                auto t = makeText(d.first, 60, sf::Color(80,200,240,120));
                t.setPosition(d.second);
                window.draw(t);
            }
        }

        // Play button
        float bw = 500.f, bh = 110.f;
        float bx = (WINDOW_WIDTH - bw) / 2.f;
        float by = WINDOW_HEIGHT * 0.52f;
        drawRoundRect(bx, by, bw, bh, 22.f,
                      sf::Color(50, 180, 100),
                      sf::Color(100, 255, 150), 3.f);
        {
            auto t = makeText("PLAY", 54, sf::Color::White, true);
            centerText(t, bx, by, bw, bh);
            window.draw(t);
        }

        // How to play summary
        float infoY = by + bh + 60.f;
        drawRoundRect(UI_PADDING, infoY,
                      WINDOW_WIDTH - 2 * UI_PADDING, 420, 18.f,
                      sf::Color(0,0,0,140));
        {
            auto t = makeText("How to Play", 44, sf::Color(100, 220, 255), true);
            t.setPosition({UI_PADDING + 30, infoY + 20});
            window.draw(t);

            std::vector<std::string> lines = {
                "1. Choose a body of water to clean",
                "2. Tap a trash cell to select it",
                "3. Choose the correct bag (1-4 keys)",
                "4. Tap the cell again to place it",
                "5. Wrong bag = bag HP loss!",
                "6. Clean all trash before time runs out",
                "7. If any bag reaches 0 HP = Game Over",
            };
            for (int i = 0; i < (int)lines.size(); i++) {
                auto li = makeText(lines[i], 34, sf::Color(220, 240, 255));
                li.setPosition({UI_PADDING + 30, infoY + 90 + i * 46.f});
                window.draw(li);
            }
        }

        // Version
        {
            auto v = makeText("v1.0  |  C++ & SFML", 28, sf::Color(100,140,160));
            v.setPosition({UI_PADDING, WINDOW_HEIGHT - 60.f});
            window.draw(v);
        }
    }

    ////////////////////////////////////////////////////////////
    // LEVEL SELECT
    ////////////////////////////////////////////////////////////
    void drawLevelSelect() {
        drawWaterBackground(sf::Color(30, 100, 180));

        // Back button
        drawRoundRect(40, 40, 160, 80, 14.f, sf::Color(50,80,120));
        {
            auto t = makeText("< Back", 36, sf::Color::White);
            centerText(t, 40, 40, 160, 80);
            window.draw(t);
        }

        {
            auto title = makeText("Choose Your Mission", 70, sf::Color::White, true);
            sf::FloatRect b = title.getLocalBounds();
            title.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, 180});
            window.draw(title);
        }

        float cardW = 280.f, cardH = 420.f;
        float spacing = 40.f;
        float totalW  = 3 * cardW + 2 * spacing;
        float startX  = (WINDOW_WIDTH - totalW) / 2.f;
        float cardY   = WINDOW_HEIGHT * 0.30f;

        std::string levelNames[3]  = {"LAKE",  "RIVER",  "OCEAN"};
        std::string difficulty[3]  = {"Easy",  "Medium", "Hard"};
        sf::Color   levelColors[3] = {
            sf::Color( 60, 180, 220),
            sf::Color( 40, 140, 200),
            sf::Color( 20,  80, 180)
        };
        std::string levelDesc[3] = {
            "Small area\nSlow contamination\nFewer trash cells",
            "Medium area\nModerate pollution\nMoving currents",
            "Vast area\nFast contamination\nHeavy pollution"
        };
        std::string timeStr[3] = {"120s", "90s", "60s"};

        for (int i = 0; i < 3; i++) {
            float cx = startX + i * (cardW + spacing);

            // Card shadow
            drawRoundRect(cx + 6, cardY + 8, cardW, cardH, 20.f,
                          sf::Color(0,0,0,100));
            // Card
            drawRoundRect(cx, cardY, cardW, cardH, 20.f,
                          levelColors[i],
                          sf::Color(200, 230, 255, 180), 2.f);

            // Level name
            auto tn = makeText(levelNames[i], 54, sf::Color::White, true);
            centerText(tn, cx, cardY, cardW, 90.f);
            window.draw(tn);

            // Difficulty badge
            sf::Color diffColor = (i == 0) ? sf::Color(80,200,80) :
                                  (i == 1) ? sf::Color(220,180,40) :
                                             sf::Color(220,60,60);
            drawRoundRect(cx + 60, cardY + 100, cardW - 120, 50, 12.f, diffColor);
            auto td = makeText(difficulty[i], 32, sf::Color::White, true);
            centerText(td, cx + 60, cardY + 100, cardW - 120, 50.f);
            window.draw(td);

            // Description
            std::istringstream iss(levelDesc[i]);
            std::string line;
            int li = 0;
            while (std::getline(iss, line)) {
                auto tl = makeText(line, 28, sf::Color(220, 240, 255));
                sf::FloatRect lb = tl.getLocalBounds();
                tl.setPosition({cx + (cardW - lb.size.x) / 2.f, cardY + 170.f + li * 40.f});
                window.draw(tl);
                li++;
            }

            // Timer
            auto tt = makeText("Time: " + timeStr[i], 30,
                               sf::Color(255, 220, 100), true);
            sf::FloatRect tb = tt.getLocalBounds();
            tt.setPosition({cx + (cardW - tb.size.x) / 2.f, cardY + cardH - 80.f});
            window.draw(tt);

            // Tap to select
            auto ts = makeText("Tap to Select", 26, sf::Color(180, 220, 255));
            sf::FloatRect tsb = ts.getLocalBounds();
            ts.setPosition({cx + (cardW - tsb.size.x) / 2.f, cardY + cardH - 40.f});
            window.draw(ts);
        }

        // Damage table summary
        float tableY = cardY + cardH + 60.f;
        drawRoundRect(UI_PADDING, tableY,
                      WINDOW_WIDTH - 2 * UI_PADDING,
                      WINDOW_HEIGHT - tableY - 40.f,
                      18.f, sf::Color(0,0,0,160));

        auto thead = makeText("Damage Table (Wrong Bag HP Loss)", 38,
                              sf::Color(100, 220, 255), true);
        thead.setPosition({UI_PADDING + 30, tableY + 20});
        window.draw(thead);

        std::string rows[] = {
            "Bio -> Non-Bio: 15%   Bio -> Rec: 30%    Bio -> Haz: 10%",
            "Non -> Bio: 35%       Non -> Rec: 20%    Non -> Haz: 15%",
            "Rec -> Bio: 25%       Rec -> Non: 10%    Rec -> Haz: 30%",
            "Haz -> Bio: 50%       Haz -> Non: 40%    Haz -> Rec: 45%",
        };
        for (int i = 0; i < 4; i++) {
            auto tr = makeText(rows[i], 26, sf::Color(200, 230, 200));
            tr.setPosition({UI_PADDING + 30, tableY + 80 + i * 46.f});
            window.draw(tr);
        }
    }

    ////////////////////////////////////////////////////////////
    // GAME SCREEN
    ////////////////////////////////////////////////////////////
    void drawGame() {
        const LevelConfig& cfg = LEVELS[(int)selectedLevel];

        // Contamination factor for visual feedback
        float contFactor = contaminationTimer / maxContamTime;
        float dirtyFactor = contFactor * (1.f - cleanliness);

        drawWaterBackground(cfg.waterColorClean, dirtyFactor);

        // ---- HEADER ----
        drawRoundRect(0, 0, WINDOW_WIDTH, HEADER_H, 0.f, sf::Color(0, 0, 0, 200));

        // Layout:
        // LEFT:   [Title "SEA GREGATE"  |  "Level: Lake"]
        // CENTRE: [Timer bar + time text]
        // RIGHT:  [Cleanliness bar + stats  |  EXIT button]

        float gridPanelW = WINDOW_WIDTH - BAG_PANEL_W - 2 * UI_PADDING; // left portion width

        // -- Title (left column, top row) --
        {
            auto t = makeText("SEA GREGATE", 36, sf::Color(80, 220, 255), true);
            t.setPosition({UI_PADDING, 8.f});
            window.draw(t);
        }
        // -- Level name (left column, second row) --
        {
            auto t = makeText("Level: " + cfg.name, 24, sf::Color(180, 220, 255));
            t.setPosition({UI_PADDING, 52.f});
            window.draw(t);
        }

        // -- Timer bar (centre of grid panel, second row) --
        {
            float remaining = maxContamTime - contaminationTimer;
            float timerFrac = remaining / maxContamTime;
            float tx   = 240.f;
            float ty   = 52.f;
            float barW = gridPanelW - tx - UI_PADDING;
            float barH = 34.f;

            drawRoundRect(tx, ty, barW, barH, 8.f, sf::Color(20, 30, 50, 220));
            sf::Color timerColor = lerpColor(sf::Color(220,60,60), sf::Color(60,200,80), timerFrac);
            drawRoundRect(tx, ty, barW * timerFrac, barH, 8.f, timerColor);

            std::ostringstream ss;
            int minutes = (int)remaining / 60;
            int seconds = (int)remaining % 60;
            ss << "Time: " << minutes << ":" << std::setfill('0') << std::setw(2) << seconds;
            auto t = makeText(ss.str(), 24, sf::Color::White, true);
            centerText(t, tx, ty, barW, barH);
            window.draw(t);
        }

        // -- Cleanliness bar (right panel, top row) --
        {
            float bx   = WINDOW_WIDTH - BAG_PANEL_W - UI_PADDING;
            float by   = 8.f;
            float barW = BAG_PANEL_W;
            float barH = 20.f;
            drawRoundRect(bx, by, barW, barH, 5.f, sf::Color(40,60,80));
            sf::Color fillC = lerpColor(sf::Color(220,60,60), sf::Color(60,220,100), cleanliness);
            drawRoundRect(bx, by, barW * cleanliness, barH, 5.f, fillC);

            // Stats text below bar
            std::ostringstream ss;
            ss << "Clean: " << (int)(cleanliness * 100) << "%   "
               << removedTrash << "/" << totalTrash << " removed";
            auto t = makeText(ss.str(), 20, sf::Color(200, 230, 255));
            t.setPosition({bx, by + barH + 3.f});
            window.draw(t);
        }

        // -- EXIT button (right panel, below stats) --
        {
            float exitW = 100.f, exitH = 32.f;
            float exitX = WINDOW_WIDTH - exitW - UI_PADDING;
            float exitY = 80.f;
            drawRoundRect(exitX, exitY, exitW, exitH, 7.f,
                          sf::Color(160, 30, 30), sf::Color(255, 100, 100), 2.f);
            auto t = makeText("EXIT", 20, sf::Color::White, true);
            centerText(t, exitX, exitY, exitW, exitH);
            window.draw(t);
        }

        // ---- GRID ----
        drawGrid(dirtyFactor);

        // ---- BAG PANEL ----
        drawBagPanel();

        // ---- NOTIFICATIONS ----
        for (auto& n : notifications) {
            float alpha = 1.f - (n.elapsed / n.lifetime);
            float rise  = n.elapsed * 60.f;
            sf::Color c = n.color;
            c.a = (uint8_t)(alpha * 255);
            auto t = makeText(n.text, 38, c, true);
            sf::FloatRect b = t.getLocalBounds();
            t.setPosition({n.pos.x - b.size.x / 2.f, n.pos.y - rise});
            window.draw(t);
        }

        // ---- INSTRUCTION HINT ----
        {
            std::string hint;
            if (selCellCol < 0)
                hint = "Tap a trash cell to select it";
            else
                hint = "Tap again or press Enter to place into selected bag";

            auto t = makeText(hint, 28, sf::Color(180, 220, 255, 200));
            sf::FloatRect b = t.getLocalBounds();
            float hintY = HEADER_H + 6.f;
            t.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, hintY});
            window.draw(t);
        }
    }

    ////////////////////////////////////////////////////////////
    // DRAW GRID
    ////////////////////////////////////////////////////////////
    void drawGrid(float dirtyFactor) {
        sf::FloatRect ga = getGridArea();
        float cs = getCellSize();

        // Clip region background
        sf::RectangleShape clipBg(sf::Vector2f(ga.size.x, ga.size.y));
        clipBg.setPosition({ga.position.x, ga.position.y});
        clipBg.setFillColor(sf::Color(0, 20, 40, 180));
        window.draw(clipBg);

        sf::Color trashColors[4] = {
            sf::Color( 80, 200,  80, 220),   // Biodegradable
            sf::Color(200,  80,  50, 220),   // Non-biodegradable
            sf::Color( 50, 160, 230, 220),   // Recyclable
            sf::Color(230, 210,  40, 220),   // Hazardous
        };
        std::string trashLabels[4] = { "BIO", "NON", "REC", "HAZ" };

        for (int r = 0; r < gridRows; r++) {
            for (int c = 0; c < gridCols; c++) {
                float cx = ga.position.x + c * cs;
                float cy = ga.position.y  + r * cs ;

                // Skip cells outside visible area
                if (cy + cs < ga.position.y || cy > ga.position.y + ga.size.y) continue;

                // Cell background
                sf::RectangleShape cell(sf::Vector2f(cs - 3, cs - 3));
                cell.setPosition({cx + 1.5f, cy + 1.5f});

                bool isSel = (c == selCellCol && r == selCellRow);

                if (!grid[r][c].active) {
                    // Empty cell - water
                    sf::Color waterCell = lerpColor(
                        sf::Color(30, 120, 180, 120),
                        sf::Color(20, 40, 30, 120),
                        dirtyFactor);
                    cell.setFillColor(waterCell);
                    cell.setOutlineColor(sf::Color(50, 80, 100, 80));
                    cell.setOutlineThickness(1.f);
                } else {
                    int ti = (int)grid[r][c].type;
                    sf::Color tc = trashColors[ti];
                    if (isSel) {
                        // Pulse selected cell
                        float pulse = 0.5f + 0.5f * std::sin(waveTime * 6.f);
                        tc.a = (uint8_t)(180 + 75 * pulse);
                        cell.setOutlineColor(sf::Color(255, 255, 100));
                        cell.setOutlineThickness(4.f);
                    } else {
                        cell.setOutlineColor(sf::Color(tc.r/2, tc.g/2, tc.b/2));
                        cell.setOutlineThickness(2.f);
                    }
                    cell.setFillColor(tc);
                }
                window.draw(cell);

                // Label inside active cells
                if (grid[r][c].active) {
                    int ti = (int)grid[r][c].type;
                    auto t = makeText(trashLabels[ti],
                                      std::max(16u, (unsigned)(cs * 0.28f)),
                                      sf::Color::White, true);
                    centerText(t, cx, cy, cs, cs);
                    window.draw(t);
                }
            }
        }

        // No scroll bar — grid fits on screen
    }

    ////////////////////////////////////////////////////////////
    // DRAW BAG PANEL  (right-side vertical panel)
    ////////////////////////////////////////////////////////////
    void drawBagPanel() {
        float panelX = WINDOW_WIDTH - BAG_PANEL_W - UI_PADDING;
        float panelY = HEADER_H;
        float panelH = WINDOW_HEIGHT - HEADER_H;
        float bw     = BAG_PANEL_W;
        float gap    = UI_PADDING;
        float bh     = (panelH - 5 * gap) / 4.f;

        // Panel background
        sf::RectangleShape panelBg(sf::Vector2f(bw + UI_PADDING, (float)WINDOW_HEIGHT));
        panelBg.setPosition({panelX - UI_PADDING / 2.f, 0.f});
        panelBg.setFillColor(sf::Color(0, 10, 25, 210));
        window.draw(panelBg);

        // Title
        {
            auto t = makeText("BAGS  (keys 1-4)", 22, sf::Color(150, 200, 230));
            t.setPosition({panelX, panelY + 4.f});
            window.draw(t);
        }

        std::string bagShort[4] = {"BIO", "NON", "REC", "HAZ"};

        for (int i = 0; i < 4; i++) {
            float by   = panelY + gap + i * (bh + gap);
            bool isSel  = (i == selectedBagIdx);
            bool isDead = bags[i].destroyed;

            sf::Color bgColor = isDead ? sf::Color(60, 20, 20) :
                                isSel  ? bags[i].color() :
                                         sf::Color(bags[i].color().r / 2,
                                                   bags[i].color().g / 2,
                                                   bags[i].color().b / 2);
            drawRoundRect(panelX + 3, by + 3, bw, bh, 12.f, sf::Color(0,0,0,80));
            drawRoundRect(panelX, by, bw, bh, 12.f, bgColor,
                          isSel ? sf::Color(255, 255, 150) : sf::Color(80,80,100),
                          isSel ? 3.f : 1.f);

            if (isDead) {
                auto t = makeText("DESTROYED", 28, sf::Color(255, 80, 80), true);
                centerText(t, panelX, by, bw, bh);
                window.draw(t);
            } else {
                // Number + short label
                auto tnum = makeText(std::to_string(i+1) + "  " + bagShort[i],
                                     36, sf::Color::White, true);
                centerText(tnum, panelX, by, bw, bh * 0.40f);
                window.draw(tnum);

                // Full name
                auto tfull = makeText(bags[i].name(), 18, sf::Color(220, 240, 255));
                centerText(tfull, panelX, by + bh * 0.40f, bw, bh * 0.18f);
                window.draw(tfull);

                // HP bar
                float hpBarW = bw - 20.f;
                float hpBarH = 16.f;
                float hpBx   = panelX + 10.f;
                float hpBy   = by + bh * 0.60f;
                float hp     = bags[i].health / 100.f;
                drawRoundRect(hpBx, hpBy, hpBarW, hpBarH, 5.f, sf::Color(30, 40, 60));
                sf::Color hpColor = lerpColor(sf::Color(220,60,60), sf::Color(60,220,100), hp);
                drawRoundRect(hpBx, hpBy, hpBarW * hp, hpBarH, 5.f, hpColor);

                std::ostringstream ss;
                ss << "HP: " << (int)bags[i].health << "%   "
                   << bags[i].itemsCollected << " items";
                auto thp = makeText(ss.str(), 18, sf::Color::White, true);
                centerText(thp, panelX, hpBy + hpBarH + 2.f, bw, 26.f);
                window.draw(thp);
            }
        }
    }

    ////////////////////////////////////////////////////////////
    // END SCREENS
    ////////////////////////////////////////////////////////////
    void drawEndScreen(bool win) {
        // Background
        sf::Color bgTop = win ? sf::Color(10, 60, 40) : sf::Color(60, 10, 10);
        sf::Color bgBot = win ? sf::Color(20, 100, 80) : sf::Color(100, 20, 20);

        sf::VertexArray bg(sf::PrimitiveType::Triangles, 6);
        bg[0] = sf::Vertex{sf::Vector2f{0.f,                 0.f},                     bgTop};
        bg[1] = sf::Vertex{sf::Vector2f{(float)WINDOW_WIDTH, 0.f},                     bgTop};
        bg[2] = sf::Vertex{sf::Vector2f{(float)WINDOW_WIDTH, (float)WINDOW_HEIGHT},    bgBot};
        bg[3] = sf::Vertex{sf::Vector2f{0.f,                 0.f},                     bgTop};
        bg[4] = sf::Vertex{sf::Vector2f{(float)WINDOW_WIDTH, (float)WINDOW_HEIGHT},    bgBot};
        bg[5] = sf::Vertex{sf::Vector2f{0.f,                 (float)WINDOW_HEIGHT},    bgBot};
        window.draw(bg);

        // Wave overlay
        drawWaterBackground(
            win ? sf::Color(40, 180, 120) : sf::Color(100, 30, 30), 0.f);

        // Big icon
        {
            std::string icon = win ? ":)" : ":(";
            auto t = makeText(icon, 160, sf::Color::White, true);
            sf::FloatRect b = t.getLocalBounds();
            t.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, 250});
            window.draw(t);
        }

        // Status title
        {
            std::string title = win ? "OCEAN SAVED!" : "GAME OVER";
            sf::Color tc      = win ? sf::Color(100, 255, 180) : sf::Color(255, 100, 100);
            auto t = makeText(title, 100, tc, true);
            sf::FloatRect b = t.getLocalBounds();
            t.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, 480});
            window.draw(t);
        }

        // End message
        {
            std::istringstream iss(endMessage);
            std::string line;
            int li = 0;
            while (std::getline(iss, line)) {
                auto t = makeText(line, 40, sf::Color(220, 240, 255));
                sf::FloatRect b = t.getLocalBounds();
                t.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, 640 + li * 60.f});
                window.draw(t);
                li++;
            }
        }

        // Stats
        float statsY = 860.f;
        drawRoundRect(UI_PADDING * 2, statsY,
                      WINDOW_WIDTH - 4 * UI_PADDING, 500, 20.f,
                      sf::Color(0, 0, 0, 160));

        {
            auto t = makeText("Session Stats", 46, sf::Color(150, 220, 255), true);
            t.setPosition({UI_PADDING * 2 + 30, statsY + 20});
            window.draw(t);

            std::ostringstream ss;
            ss << "Trash removed: " << removedTrash << " / " << totalTrash;
            auto t2 = makeText(ss.str(), 38, sf::Color(200,230,200));
            t2.setPosition({UI_PADDING * 2 + 30, statsY + 90});
            window.draw(t2);

            ss.str("");
            ss << "Cleanliness: " << (int)(cleanliness * 100) << "%";
            auto t3 = makeText(ss.str(), 38, sf::Color(200,230,200));
            t3.setPosition({UI_PADDING * 2 + 30, statsY + 150});
            window.draw(t3);

            // Bag status
            for (int i = 0; i < 4; i++) {
                std::string status = bags[i].destroyed ? "DESTROYED" :
                    std::to_string((int)bags[i].health) + "% HP";
                sf::Color sc = bags[i].destroyed ? sf::Color(255,80,80) :
                               sf::Color(80,220,120);
                std::string line = bags[i].name() + ": " + status +
                                   "  (" + std::to_string(bags[i].itemsCollected) + " items)";
                auto tl = makeText(line, 32, sc);
                tl.setPosition({UI_PADDING * 2 + 30, statsY + 220 + i * 55.f});
                window.draw(tl);
            }
        }

        // Tap to continue
        {
            float pulse = 0.5f + 0.5f * std::sin(waveTime * 3.f);
            sf::Color tc(200, 230, 255, (uint8_t)(140 + 115 * pulse));
            auto t = makeText("Tap anywhere to continue", 42, tc);
            sf::FloatRect b = t.getLocalBounds();
            t.setPosition({(WINDOW_WIDTH - b.size.x) / 2.f, statsY + 530});
            window.draw(t);
        }
    }
};

////////////////////////////////////////////////////////////
// MAIN
////////////////////////////////////////////////////////////
int main() {
    SeaGregate game;
    game.run();
    return 0;
}