# v2.0.0-alpha.12
**New**
- Render: SAVE & STOP and CANCEL buttons on screen. The Stop key now saves the part already rendered; F4 cancels.
- UNCOMBINE: split a combined macro and edit or re-record each player.
- Editing: stop or press Record during playback to redo the macro from that moment; Save overwrites it (old file kept as .bak).
- Gravity lock: portals, pads and orbs turn the icon but the controls stay in normal gravity.
- Show players (2s) button marks Player 1 and 2.
- The menu key also closes the menu, and the menu reopens where you left it.
- Macros load in the background with a loading ring.

**Bug fixes**
- Combined macro where one player went slow: while recording one player the other one now replays, and speed portals also work for a switched off icon.
- Combine warns when the two takes ran at different speeds.
- Menu rows no longer touch each other or the panel edge.
- Late or missing hold glitches: recorded clicks are no longer filtered (Spam guard removed).
- Scarlet Utils click spam while recording or playing.
- An edited, shorter take was replaced by the old one when stopping.
- Holding through a respawn is kept.
- Rendering at very high settings falls back to what the PC can encode.
- Speed tab label colour; speed keys no longer share F6 / F7.
- Speed tab: two speed hack slots with keys, Toggle or Hold (hold turns it on or off), and on screen S1 / S2 buttons.
- Matte menu switch (replaces Banana liquid glass).
- Wider macro list tabs with a count for each kind.
- Buttons update the menu without fading it again, and the list keeps its scroll position.
- Fix attempt for slow or uneven frame advance, and for music drifting from rendered video.
- Macro list groups: Today, This week, This month, Older, or by first letter. Round smooth scrollbar.
- SIMPLE MACRO button: a plain bot with no Player 1 / 2 picking.
- Banana liquid glass style.
- Menu fades in and out, smoother tab changes.
- Much faster rendering, with automatic GPU encoder pick.
- Combine now shows a clear "Combined + Saved" (or not saved) banner.
- Assist tab shows whether Scarlet Utils is detected.

**Bug fixes**
- Phones: swiping the macro list scrolls it, even when the swipe starts on a button.
- Macro list no longer disappears or loses its buttons while scrolling (mainly GD 2.2091).
- Macros always play at normal speed, even if you recorded slowed down.
- Less lag during record and play (status text updates once per frame).
- Fixed click spam when recording one player with Scarlet Utils; new Spam guard (max CPS).
- Stopping a macro no longer leaves the icon holding.
- Macros saved at another TPS are converted.
- Silicate .slc (v2, v3) macros can be loaded.
- AMF / GPU encoder errors are skipped quietly and another encoder is used.
- Render uses fixed physics steps per picture and honors Noclip, so it matches normal playback.

**New stuff**
- Menu rebuilt from zero: black and banana yellow, round buttons, a sharper font and a new icon.
- PLAYER 1 and PLAYER 2 buttons. Pick one or both, then record, play, save, load or combine.
- While you record one player, the other stays hidden, idle and cannot die.
- Files tab: load, rename and delete your .gdr macros.
- Frame advance: hold Step to keep going, and choose how fast.
- Render a macro to mp4 with the level music and no UI (PC). FFmpeg downloads from inside the menu.
- Keys tab to rebind everything.
- The mod can update itself from GitHub releases.

**Heads up**
- Render records the level song, not sound effects or song triggers.
- Removed the empty Prediction and Edit tabs.

# v2.0.0-alpha.1
**New stuff**
- Rebuilt the whole mod from zero, with a new banana icon and a new button in the main and pause menus.
- New glassy menu with a sidebar. Numpad 6 opens it and pauses the level.
- Record P1 and P2 on their own, Combine them, then hit Play both. Simple mode is there for normal levels.
- The player you're not recording gets hidden and can't die.
- Frame advance, speed control and noclip.
- Name your replay. Finishing the level saves it for you.

**Fixes**
- Dying in practice only redoes the part after your checkpoint now.
- Record starts where you are and keeps going until Stop.
- Practice respawns keep much more of your player's state.
- Squashed the build errors on 2.2081 and 2.2091.

**Heads up**
- 64-bit only. Render and some Assist toggles aren't ready yet.
