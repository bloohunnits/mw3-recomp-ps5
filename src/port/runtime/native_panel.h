#pragma once
// A page of the runtime's own inside the title's menus: a menu of the title's, made of copies of its Friends page's items, that
// its own menu code opens, dims behind, draws with its fonts and closes. What it says is set from here (friend_code_page.cpp).
// MW3's Special Ops title only; elsewhere Ready() is false and the page is drawn over the picture as before.
#include <cstdint>
#include <string>
#include <vector>
struct PPCContext;

namespace native_panel
{
    // Places are the title's, 640 across and 480 down, from the middle of the screen: the frame is -266 to 266, 20 to 390.
    enum class Font : uint8_t { Text, Title };
    enum class Side : uint8_t { Left, Middle, Right };
    struct Words { std::string text; float x, y, width; float size = 0.375f; Font font = Font::Text; Side side = Side::Left; uint32_t colour = 0xFFFFFFFF; };   // colour: RGBA
    struct Fill { float x, y, width, height; uint32_t colour; };
    struct Page { std::vector<Fill> fills; std::vector<Words> words; float half = 266.667f, top = 20, bottom = 390; };   // the frame: its half width, top and bottom

    bool Ready();                       // the title's Friends menus are loaded and could be copied
    void Show(Page page);               // opens, or changes what is shown
    void Hide();
    bool Lost();                        // once: the title closed it by itself
    bool Front(unsigned char* base);    // it is the menu in front
    // Where the title's menus offer this program's settings: the row of the Special Ops menu is chosen, or the
    // first screen with its X; and Play, the row that opens the friends to play with.
    enum class Offer : uint8_t { None, Row, Prompt, Play };
    Offer Offered(unsigned char* base);
    // Closes the title's Friends pages with the panel, for a lobby to open.
    void Leave();
    bool InMenus();                     // the title is at its Special Ops menus, in no game and no question of its own
    // The settings, as the title's Options page is: a list down the left with the title's bar on one row, and what each is set to beside it.
    struct ListRow { std::string name, value; uint32_t colour = 0xFFFFFFFF; bool group = false; };   // group: a line above it
    struct ListBar { std::string name, value; float part; };               // beside the rows, in place of their values: how much of the whole
    struct List { std::string title; std::vector<ListRow> rows; std::vector<ListBar> bars; int chosen = 0; std::string about; uint32_t aboutColour = 0xFFFFFFFF; };
    bool ListReady(unsigned char* base);   // the menu in front has the parts for it, or a page of it is open
    void ShowList(List list);
    void HideList();
    bool ListLost();                       // once: the title closed it by itself

    // On the title's own thread, once a frame.
    void Frame(PPCContext& ctx, unsigned char* base);
}
