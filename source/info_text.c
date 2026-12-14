#include "info_text.h"

// Each topic must fit INFO_TEXT_LINES lines of INFO_TEXT_W pixels (tests/test_text.c).
const InfoTab g_info_tabs[INFO_TABS] = {
    { "Basics", 6, {
        { "Combining",
          "Drop one element onto another on the workspace to combine them. If the two make "
          "something, it takes their place.\n\n"
          "There are 500 elements to discover, all starting from Fire, Water, Earth and Air. "
          "The counter at the top of the top screen shows how many you have found." },
        { "The workspace",
          "The felt on the bottom screen is your workspace. Drag elements around it, and drop "
          "them onto each other to combine them.\n\n"
          "To take one off, drag it onto Clear or back onto the toolbar. Tap Clear to take "
          "everything off. Taking elements off is free." },
        { "The toolbar",
          "The toolbar along the bottom holds five elements and the Palette button. Drag an "
          "element up from it, or tap it, to put one on the workspace.\n\n"
          "New discoveries fill empty slots. To keep a favourite handy, drop it onto a slot." },
        { "The top screen",
          "The top screen shows the last element you touched: its picture, category, recipe "
          "and description. A new discovery stays there until you touch something else.\n\n"
          "Messages appear along the bottom, and your Aether sits in the middle of the ribbon." },
        { "The Map",
          "Tap the map in the top-right corner (or press X) to see the land around the "
          "Aetherium, your home: the workbench, the Palette, the Guestbook and Info.\n\n"
          "Tap a place to read about it, and tap it again to go there. Locked places open up as "
          "you discover more." },
        { "Saving and settings",
          "The game saves by itself: after every discovery, a little after the workspace "
          "changes, and when you close it.\n\n"
          "START opens the menu: music and sound volume, the weave prompt, visitors, Start over "
          "(erases everything) and Save & quit." },
    } },
    { "Palette", 4, {
        { "Opening it",
          "Tap Palette at the end of the toolbar, or press R, to see every element you have "
          "discovered. Tap one (or use the D-Pad) to see its details on the top screen.\n\n"
          "Close it with Close, Palette, B, R or START." },
        { "Placing elements",
          "Drag an element out of the page: the page steps aside while you drag. Drop it on the "
          "workspace to place it, on another element to combine them, on a toolbar slot to "
          "put it there, or on Clear to let it go.\n\n"
          "A puts the selected element on the workspace and keeps the page open." },
        { "Toolbar slots",
          "Press X, choose a slot with Left and Right, then press A to put the selected element "
          "in that toolbar slot. B cancels.\n\n"
          "You can also drag an element from the page straight onto a slot." },
        { "Sorting and searching",
          "Tap Sort (or press Y) to sort by the order you found them, A to Z, or category.\n\n"
          "Tap the search box (or press SELECT) to find an element by name. Tap the x in the "
          "box to clear the search. Drag the right edge to scroll." },
    } },
    { "Aether", 6, {
        { "What it is",
          "Aether is the game's money: the gem in the middle of the top screen's ribbon. It buys "
          "elements, hints and weaving.\n\n"
          "When it goes up, the gain rises beside the counter; when it goes down, the cost sinks "
          "in red." },
        { "Prices",
          "Every element has a price, shown on a small tag in the toolbar and the Palette. "
          "Fire, Water, Earth and Air are free.\n\n"
          "You pay when an element lands on the workspace from the toolbar or the Palette. "
          "Dropping it on a slot or on Clear costs nothing. A red tag means you can't afford it." },
        { "Earning Aether",
          "A new discovery pays back its full price. Making something you already know pays "
          "nothing.\n\n"
          "Visitors pay well for what they ask for: see the Visitors tab. The Market, on the "
          "Map, pays 5 times the price for the three elements in demand there each day." },
        { "Failed combinations",
          "Dropping two elements together that make nothing costs 1 Aether "
          "(nothing if you have none).\n\n"
          "If you have 100 Aether, the game may offer to weave something new from the pair "
          "instead: see the Weaving tab." },
        { "Make or buy",
          "You can always build an element from scratch for free, starting from the four base "
          "elements. Or buy it ready-made to save time.\n\n"
          "Buying the ingredients for a discovery never loses money, because the discovery pays "
          "its price back." },
        { "The Mystic's Shack",
          "The Mystic's Shack, on the Map, trades Play Coins for Aether: 5 Aether "
          "for each coin. You get 10 coins daily, even on days away. You can hold 300.\n\n"
          "Choose how many to give, then confirm. Any "
          "coins you give can't be taken back. Once the Battlefield appears, he trades them for "
          "its energy too." },
    } },
    { "Battle", 5, {
        { "The Battlefield",
          "At 50 discoveries the fog lifts on the Map and the Battlefield appears. Go there to "
          "fight its creatures with spells. Corvin, the keeper before you, explains it there.\n\n"
          "The top screen shows the creature, its hit points and what you know about it. The "
          "bottom screen is your workbench. B or the map button goes back to the Map." },
        { "Casting spells",
          "Put two elements on the workbench and drop one onto the other. On the Battlefield "
          "they don't combine: they become a spell, cast at once, and both are used up.\n\n"
          "A spell's damage is the two elements' prices added together (at least 4 each). "
          "Each spell costs 5 energy." },
        { "Weak and resist",
          "Each creature is weak to some hidden types and resists others (see Hidden types in "
          "the Visitors tab). An element with a weak type does double damage; one with a "
          "resisted type, half.\n\n"
          "WEAK or RESIST shows on the hit, and the top screen fills in what you've found." },
        { "Energy",
          "You have up to 100 energy, and it comes back at 1 a minute, even while the game "
          "is off.\n\n"
          "The Mystic's Shack trades Play Coins for energy too: 5 for each coin. Choose Energy "
          "above the amount to give." },
        { "Rewards",
          "A beaten creature pays its hit points in Aether and leaves 1 to 3 elements on your "
          "workbench, free, for spells or combining.\n\n"
          "Very rarely, one is an element you haven't found yet. The next creature comes a "
          "moment later: the more you've discovered, the tougher they are." },
    } },
    { "Hints", 2, {
        { "Using a hint",
          "Tap Hint (or press Y) when you are stuck. The top screen shows an element you can "
          "make right now and one of its ingredients.\n\n"
          "Use another hint to see the whole recipe. Looking at a hint again is free, and it "
          "goes away once you make the element." },
        { "Getting hints",
          "A new game starts with 3 free hints. The Hint button shows how many you have left.\n\n"
          "After that, each hint costs 100 Aether: the button shows the price, and pressing it "
          "buys one and uses it straight away." },
    } },
    { "Visitors", 6, {
        { "Who they are",
          "Once you have made 15 discoveries, small hooded visitors start to drop by, one at a "
          "time. They walk in from the bottom right and stand on the toolbar's edge.\n\n"
          "Most come because you discovered their job, like the Farmer or the Sailor. The "
          "Wanderer comes from the start." },
        { "Answering",
          "Each visitor asks for something in a speech bubble. Tap them to hear it again.\n\n"
          "Drag an element onto them to answer. A request has several right answers and one "
          "they like best. A wrong answer costs nothing: they just shake their head." },
        { "Hidden types",
          "Every element has hidden types: hot, food, sharp, a shelter and so on. Many requests "
          "ask for a type, or two at once: something hot to eat takes anything hot that is "
          "also food.\n\n"
          "The game never shows types. Think about what a thing is like, and listen when they "
          "say you were close." },
        { "Payment",
          "A right answer pays twice the element's price, and their favourite pays five times "
          "its price (at least 5 and 10 Aether).\n\n"
          "Giving an element straight from the Palette only charges its price if they take it." },
        { "Stories and the Guestbook",
          "Some visitors have a storyline: a few requests in a row that tell a small story.\n\n"
          "START -> Guestbook shows everyone you have met, how often you helped them and how "
          "far their story has got." },
        { "Sending them away",
          "Pick a visitor up and drop them on Clear to send them away. Dropped anywhere else, "
          "they fall and walk back.\n\n"
          "The more you play, the sooner the next one comes. START -> Visitors turns them off." },
    } },
    { "Weaving", 5, {
        { "What it is",
          "When two elements make nothing and you have 100 Aether, the game offers to weave "
          "something new from them. That pair makes your element from then on.\n\n"
          "START -> Weave prompt turns the offer off. Backing out before the end spends nothing." },
        { "Making one",
          "Give it a name and a description (tap a field for the keyboard), pick a category "
          "and choose its types, then draw its 32x32 picture. Visitors ask by type.\n\n"
          "Tools: pencil, eraser, fill and eyedropper, three brush sizes and a set of colours. "
          "L and R undo and redo. Weave! spends the 100 Aether." },
        { "Woven elements",
          "A woven element takes the pair's place, fills an empty toolbar slot and joins the "
          "Palette. Its price is its two ingredients' prices plus 20.\n\n"
          "Woven elements don't count toward the 500 and earn no Aether. You can weave up to "
          "200. Each is signed with your 3DS name." },
        { "Sending",
          "Map -> Scrying Pool -> Send turns one of your woven elements into a QR code on "
          "the top screen. It is also saved as a picture in the Shared folder on the SD card.\n\n"
          "Only elements woven from two of the game's own elements can be shared." },
        { "Receiving",
          "Map -> Scrying Pool -> Receive opens the outer camera: point it at a friend's "
          "code. The game checks the code, then asks to add the element.\n\n"
          "It joins your collection for free and keeps its creator's name." },
    } },
};
