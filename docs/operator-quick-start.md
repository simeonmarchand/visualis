# Operator quick start

This guide is for the volunteer running Visualis during a service. It covers the controls you need on a Sunday morning. Keys are for a Mac keyboard. ⌘ is Command, ⌥ is Option, and ⇧ is Shift.

The slide keys work only in Show mode (⌘1), and only when you aren't typing in a text field. Press Esc once to leave a text field, and the keys control the slides again. Outside a text field, Esc is Clear All. The ⌘ keys work in every mode, even while you type, but not while a dialog or menu is open. The keys that act on a slide or a template are the exception. They're listed under All keys.

The keys and the clicker work only while the main Visualis window, or a window that shows an output, is in front. After you use Settings, close it (⌘W) or click the main window's title bar. Then press a key or the clicker.

Edit mode and Theme mode never show the sidebar or the right rail. The right rail holds the preview and the clear buttons. Press ⌘1 to return to Show mode. If the right rail is hidden in Show mode, click the toolbar button whose tooltip says **Show Preview & Outputs**.

**Headers and items.** A service is a list of items, such as songs, readings, media and presentations. Headers are dividers that group the items, for example "Worship" or "Sermon". A header never shows on the audience or stage output, and Next skips over it. In the sidebar, click the arrow next to a header to hide or show the items under it. In the center, click the arrow on an item's title row to hide or show its slides.

## Before the service

1. **Check the outputs.** In the toolbar, the **Audience** and **Stage** buttons are green when each output is on its display. If either button is amber and reads "Off", click it to turn the output back on. If either is grey, Visualis can't find its display. Check the cable. To pick which display each output uses, open Settings (⌘,) and choose Displays.

   To check a projector's focus, color and edges, scroll down to **Test pattern** on the same Displays page. Pick a pattern and an output. **Identify** shows which output is on which display. The pattern covers whatever that output shows. To remove it, pick **None**, click **Stop** in the main window, use **Clear All**, close Settings, or take a slide live. Black and the logo don't remove it.

   If the picture spills over the edge of the screen, or the screen isn't a full rectangle, set up a mask once for the room. See [Masks](#masks).

   To check that the outputs run smoothly on the real displays, play a background video. Then select **Show performance statistics on the outputs** at the bottom of the Displays page. Each output shows its statistics in the top left corner:

   - The output's resolution and its display's refresh rate.
   - The frames drawn in the last second. A still slide says "Idle", because Visualis draws only when something changes. That's normal.
   - The longest gap between two frames while something moved. For a 30 fps video, 33 to 50 ms is normal, because each frame waits for the display's next refresh. With no video playing, a fade on a 60 Hz display should stay near 17 ms.
   - For a playing video, its own frame rate, the frames that arrived at this output, and the frames that the output drew. If far fewer frames arrive than the video's rate, the Mac can't play the file fast enough. A frame is dropped when the next one replaces it before the output draws it.
   - The video memory that all of Visualis uses.

   The audience and the stream both see the statistics. The statistics stay on while you take slides live. To turn them off, click **Turn Off** in the main window. They are always off when Visualis starts.

   To see what an output shows without looking at its display, click **Show in a Window** under that output on the Displays page. This works with no display connected, so you can rehearse or check a stage layout anywhere. If the output is black, off, or showing the logo or a test pattern, the window shows what people would see. The keys and the clicker work while the window is in front, so Esc clears the outputs. To close the window, press ⌘W. The output doesn't change when you open or close the window.
2. **Open the service.** In the sidebar, click **Services**, then click the service. Its items appear in the sidebar, and the center shows the whole service as slide tiles. If you aren't in Show mode, press ⌘1, or click the first mode button in the toolbar (its tooltip says Show).
3. **Check the media.** When you open a service, Visualis checks its media files. A red **!** next to an item means a file is missing or damaged. Hover over the **!** to see which file. Click it to open the item's menu, and choose **Relink media…** to pick the file again. If **Relink media…** is greyed out, the missing file is the song's own background: the tooltip says so, and you fix it in the song editor. An amber **!** means the item shows, but not as it was set up. For example, its template is missing, or its presentation file changed since it was imported. A cloud mark on a tile means the file is still in iCloud. See [A tile has a cloud mark](#a-tile-has-a-cloud-mark). To check again, open the service's **…** menu and choose **Check media**.

   Some items in the list also carry a text label. "(song not in library)" or "(confirm: …?)" marks a song that you still need to link to a library song. "(needs a file)" marks a media item with no file. To list both kinds as problems, choose **Pre-service check…** in the same **…** menu. It also lists songs with no lyrics to show. To fix one of those songs, write the lyrics, enable the slides that have them, or choose an arrangement that plays them. If the song is an instrumental, set a background on one of its slides or groups, and the check leaves it out.
4. **Check that the text fits.** When a slide has too much text for its box, Visualis shrinks the text. If the text still doesn't fit at the smallest size, Visualis cuts off the end and the audience sees "…". Slides with cut text have an amber warning mark in Show, Edit and Reflow. Hover over the mark to see which text is cut. To fix the slide, split it in two, shorten the text, or make the box bigger. To list every slide with cut text in the service, open the service's **…** menu, choose **Pre-service check…**, and look under **Slide text**. Visualis measures the text for the audience display only. It doesn't check the stage display, a livestream that has a different shape, or a lower third that goes only to the livestream.
5. **Pick a background** if the first item doesn't have its own. In the right rail, under **Background**, click **Choose…**. The background you pick goes on the audience output at once.

## Running the service

1. **Go live.** Click a slide tile to send it to the audience and stage outputs at once. You can also click an item in the sidebar and press Return to take its first slide live. If that item is already live, what Return does depends on the item's mark. If the mark says **LIVE** or **STREAM**, Return does nothing. If it says **CLEARED**, **BLACK** or **LOGO**, Return brings back the slide you were on. A picture or video item also says **CLEARED** after you pick another background. In that case, Return brings back the item's own picture or video. If a test pattern covers the audience output, Return removes it and shows the slide you were on. The **Live Output** preview in the right rail shows what the audience sees.
2. **Step through slides.** Use these keys:
   - Next slide: Right Arrow, Down Arrow, Space or Page Down
   - Previous slide: Left Arrow, Up Arrow or Page Up

   After the last slide of an item, Next moves to the first slide of the next item. Most clickers send Page Down and Page Up, so they work without any setup.

   Hold down one of these keys to keep stepping. Every other Show mode key acts once per press, however long you hold it.
3. **Jump to a group.** Press Shift and a group's hot key to go to the next group with that key in the live song. If there isn't one after the current slide, it goes back to the first one. By default the hot key is the group's first letter. For example, Shift+C goes to the next chorus, and Shift+V goes to the next verse. Groups that start with the same letter share a key, such as Verse and Vamp, unless someone changes it in Settings, under Groups. Song tiles show each group's hot key.
4. **Find something fast.** Press ⌘F in any mode to search songs, lyrics, media and Bible verses. Each result has buttons on its right:
   - **Show live** is the orange button. It takes a song or a Bible verse live immediately. It doesn't add the item to the service, so Next stops at the item's last slide. To carry on, click the next item in the sidebar and press Return.
   - **Add to service** (the + button) adds a song, verse or media item to the service, after the selected item.

   Pressing Return or clicking a song opens it in Edit mode, where the slide keys don't work. Press ⌘1 to get back to Show mode. For a Bible result, Return or a click adds it to the service after the selected item, without taking it live: click its slide to take it live. After you click **Add to service**, the search results stay open and the search box keeps the keys. While the results are still showing, press Esc once to close them. If they've already closed, don't press Esc: in Show mode it's Clear All.

   **Use another Bible translation.** When you type a reference, such as John 3:16, the available translations appear under it. Your church's default is already chosen. To choose another, click it, press ⌘T to move to the next one, or type it after the reference, as in "John 3:16 BSB". **Add to service**, Return and **Show live** all use the translation you choose. Your choice applies to this passage only and doesn't change your church's default. If the translation you choose doesn't have the passage, the result says so, and **Show live** leaves the screen as it is. Each recent passage shows the translation you used.

### Right-click

Right-click almost anything in Visualis to open a menu of actions for it. You can also Ctrl-click, or click the trackpad with two fingers. An outline shows what the menu applies to.

- **A slide.** If you right-click one of several selected slides, the menu applies to all of them. If you right-click a slide outside the selection, the menu is for that slide only, and the selection stays. Some commands still end the selection, such as **Paste**. For a slide of a reading, text item, presentation or media item, the menu has the commands that apply to its item.
- **An item's header in Show mode.** The menu has the same commands as the item's menu in the sidebar. It also has commands to edit the item or hide its slides.
- **The live preview.** You can choose what the preview shows, find the live slide in the grid, or clear the screen.
- **Other menus.** You can also right-click search results, the cards and buttons in the right rail, and the Audience, Stage and MIDI buttons.
- **Empty space.** In Show mode, you can add an item or change the view. In a sidebar list, you can add or import the kind of thing that list holds.
- **A box in Edit or Theme.** The menu applies to the box under the pointer, even if another box is selected. If boxes overlap, it applies to the top one. To change the slide's background, right-click the slide where there's no box. To zoom or to show rulers and guides, right-click the area around the slide.
- **Copying a box in Theme.** Right-click a box to cut, copy, paste or duplicate it, bring it to the front, or send it to the back. To paste a box into another template, open that template and press ⌘V, or right-click the slide and choose **Paste Box**. If a command is dimmed, point at it to see why. Visualis keeps the copied box until you copy another one or open another library. If the template is in use, the screen shows the change at once.
- **A text field.** The menu has **Undo**, **Redo**, **Cut**, **Copy**, **Paste**, **Delete** and **Select All**. You can't copy a password or an API key.
- **A list in Settings or in a dialog.** The menu has the same commands as the row's buttons. In the song usage report and the MIDI cue log, you can copy one row or all of them.
- **A banner or a message.** Choose **Copy** to copy the whole message. You can then send it to someone who can help.

A right-click doesn't change what's on screen.

You can right-click something else while you're typing in a field, such as a slide's notes. Your text stays in the field, unsaved, while the menu is open. Most fields save it when you choose a command, click elsewhere or go to another field. Right-clicking another text field saves the first one, as clicking it does.

To close the menu, press Esc or click outside it. That click only closes the menu, so you can safely click on a slide.

To choose a command in one movement, hold the button down, drag to the command and let go.

### Slide labels

A label marks a song slide for you, such as "Instrumental" or "Repeat". It shows on the slide's tile in Show and Edit mode. It never shows on an output. It doesn't change what's on screen, so you can label the live slide.

- To label a slide, right-click it, choose **Label**, then pick a label. To remove the label, pick **None**. In Edit mode, you can also use **Label** in the Slide tab.
- To label several slides at once, press ⌘A in Show mode first. See "All keys" below.
- To change the list, open Settings (⌘,) and choose **Labels**, or choose **Edit labels…** in the menu. You can add, rename, color, move and delete labels. A new name or color shows on every slide with that label. If you delete a label, its slides keep the name but lose the color.

### Bulleted and numbered lists

Visualis can put a bullet or a number before each line of a text box. Use this for sermon points or announcements.

- To make a list, select one or more slides in Edit mode and open the **Slide** tab, or click the text box and open the **Text** tab. Set **List** to **Bullets** or **Numbers**. To make every slide of a template a list, set **List** in Theme mode.
- Type each point on its own line. Don't type the bullet or number. With **Align** set to left, the extra lines of a long point align with the text of its first line, not with the marker. An empty line gets no marker and doesn't use up a number.
- Each slide's numbers start at 1. If you split a slide, the second slide also starts at 1.
- Bible passages and the stage's own text boxes don't show lists.

### Scrolling text

A long notice can scroll through its text box as one line, like the ticker on a news channel. For example, to run a notice along the bottom of a slide:

1. In Theme mode, make a template for the notice. Move and resize its text box into a wide strip along the bottom.
2. In the **Text** tab, set **Scroll** to **Left**. Use **Right** for Hebrew and Arabic.
3. Set **Speed**, which is the percentage of the screen's width that the text moves each second. At 10%, a word crosses the whole screen in ten seconds.
4. Give the slide this template and take it live.

More about scrolling text:

- You can also set **Scroll** for the selected slides in Edit mode, in the **Slide** or **Text** tab.
- If you type more than one line, the lines follow each other with a gap between them.
- The text moves only on the live outputs and in the live preview. The slide tiles and the editors show it still.
- The text starts from the beginning when its slide goes live, and when you show it again after clearing it.
- If the next slide has the same text in the same box, the text keeps scrolling without a restart. A notice that a template puts on every slide therefore keeps scrolling while the lyrics change.
- **List**, **Scaling**, **Align** and **Line Height** have no effect on scrolling text.
- A fill always covers the area behind the whole box, not only the area behind the lines.
- Bible passages and the stage's own text boxes don't scroll.

## Clearing the screen

Each button is in the right rail under the preview. The keys work in Show mode.

| Action | Button | Key | What it does |
| --- | --- | --- | --- |
| Clear everything | **Clear All** | Esc | Clears the text, the lower third, the background and the props. Also turns off black or the logo, and ends a test pattern. |
| Clear the text | **Clear Text** | C | Removes the text. The background stays. |
| Clear the background | **Clear Bg** | B | Removes the background. The text stays. The button then reads **Show Bg**. Click it to bring the background back. |
| Clear the props | **Clear Props** | | Takes every [prop](#props) off the screen. The slide stays. |
| Go to black | **Black** | . (period) | Covers the audience output with black. Press again to turn it off. |
| Go to the logo | **Logo** | F12 or L | Covers the audience output with the church logo. Press again to turn it off. |

The slide you took live and its item's header are marked **LIVE** while the audience sees the slide. When the audience stops seeing it, the mark immediately turns from orange to grey and shows one of these words:

- **CLEARED** means the slide's text is off the screen. If you clear only the background, the slide stays **LIVE**. For a slide with no text, such as an image or a video, **CLEARED** means the picture is off the screen.
- **BLACK** or **LOGO** means black or the logo covers the audience output. If the logo's file is missing, the mark says **BLACK**, because the audience sees black.
- **STREAM** means the slide is a lower third set to **Livestream only**. The livestream shows it, but the audience doesn't see it.

In the sidebar, the live service shows the same word. The live item's bar and icon are grey whenever the word isn't **LIVE**. In the right rail, the badge over the preview says **BLACK** or **LOGO** while one of them is on, and **STREAM** when only the livestream shows something.

Edit mode and Reflow mode mark the live slide with the same words. When the song or reading you have open is live, a bar at the top says **On screen now**. If the audience can't see it, the bar gives the reason, such as **Live, but cleared**.

While a song from the service is live, Visualis doesn't save what you type in Reflow or show it to the audience. The bar says **Changes not on screen**. The audience and the slides beside the text still show the saved words.

- **Apply** (⌘Return) saves your typing and shows it to the audience. Undo reverses the whole change.
- **Discard** brings back the saved words. Undo brings back your typing.
- You can go to Show or Theme, or open another song, and Reflow keeps your typing. Before Edit opens that song, it asks you to apply or discard your typing.
- Visualis saves your typing when the song is no longer live, and when you quit. If the song's words changed in the meantime, it keeps your typing for you to apply or discard, even after you quit.
- **Song changed elsewhere** means the song's words changed after you started typing, for example in a Planning Center update. You choose which words to keep. **Apply** replaces the new words with yours, and **Discard** keeps the new words.
- If the song is deleted, a message at the top of the window lets you copy your typing.
- Apply or discard your typing before you restore a backup or change the library. Until you do, Visualis blocks the action and tells you which song has the typing.

If a song isn't live, or you took it live from the Songs list, Visualis saves as you type. If the song's words changed elsewhere while you had it open, the bar says **Song changed elsewhere** when you type, and you choose.

When Theme mode shows a template that the live slide uses, a bar at the top says **Used on screen now**. The audience sees changes to that template's text and boxes at once. A new background on a lyrics, scripture or title template appears when you go to the next slide. It doesn't appear if the slide's background is set somewhere else, such as on the song.

The bar says **Changes don't show yet** when the live item isn't in the service, such as a looked-up passage or an item you removed. It also says so when the item can't be shown again as it is now. The screen then stays the same until something else goes live.

For the stage template in use, the bar says **On the stage now**.

The mark doesn't change when an output is off or shows a test pattern. **NEXT** still marks the slide that the next-slide keys go to.

Taking any slide live also turns off black or the logo. Black and the logo never cover the slides on the stage output. If the stage template has a box that mirrors the audience output, that box shows black or the logo, as the audience sees it.

The **Logo** button reads **No Logo** until someone sets a logo in Settings, under General. The button reads **Logo Missing** in two cases. In the first, the logo's file is gone, and the audience output shows black instead of the logo. In the second, the app couldn't read the saved logo, and the button does nothing when you click it. Point at the button to see the reason.

On many Mac keyboards, F12 works only while you hold Fn. Use L if F12 doesn't work. On many clickers the blank button sends a period, so it goes to black. If yours removes the background instead, it sends B: use the **Black** button or the period key.

The toolbar also has a **Clear All** button at its right end. The button works in every mode. Use it to clear the screen in Edit, Reflow or Theme, where the Esc key doesn't clear. The button is red while there is something to clear. It shows **BLACK** or **LOGO** while one of them is on.

### When Visualis asks first

Visualis asks before you do any of these:

- **Quit** while the audience, stage or livestream output shows something.
- **Turn off the audience output** while the audience sees something. Visualis doesn't ask when you turn it back on, or when you use the stage and livestream buttons.
- **Disable or delete the live slide** in Edit mode. Visualis also asks before you remove the slide's group from the song or from the arrangement's order.
- **Remove the live slide's group from the order** in Show mode's Arrangements bar, if the group is in the order only once. You can't undo this in Show mode.
- **Remove the live blank step from a Planning Center order** in Show mode's Arrangements bar, if it's in the order only once. A blank step is a step that the song has no group for, such as "Intro". The bar shows it as an outline with no color. You can move or remove it like any other step. If you make a **New** arrangement while a blank step is live, Visualis asks you to confirm first, because the new arrangement leaves out the blank steps. You can't undo removing the live blank step or making the new arrangement.
- **Switch to an arrangement without the live slide.** You switch when you pick another arrangement for the live service item. You also switch when you make another arrangement the song's default, in Edit mode or in Show mode's Arrangements bar.
- **Undo or redo a change to the live song** in Edit or Reflow mode, if that would take the live slide off the screen. For example, Undo can bring back an arrangement that doesn't have the slide. Visualis doesn't ask if only the slide's words or look change.

After you use **Clear All**, Visualis stops asking before these actions, with one exception. It still asks before you quit if the stage output shows a stage message or timer. In Show mode, you can then delete, cut or disable the slide you cleared.

A slide hidden by black or the logo still counts as live, because it comes back afterwards. Visualis always asks before you delete an arrangement.

**Cancel** is the default, so Return and Esc both cancel. While the question is open in Show mode, the other live keys, a clicker and MIDI keep working. If you clear the screen, the question closes and Visualis does nothing else. A click outside the question only cancels it. To change slides or clear the screen, use the keys.

If you log out of the Mac, restart it or shut it down, Visualis quits without asking.

## Backgrounds and video

The **Background** card in the right rail controls the live background:

- **Choose…** picks a still image or a video from the media library.
- **None** removes the background and forgets it.
- The previous and next buttons appear when you started the background from a playlist that has at least one other file. See [Media playlists](#media-playlists).
- **Show** appears after you clear the background. It brings the background back at once.
- **Fade Out** fades the background out. The button then reads **Fade In**, which fades it back in.

For a video, the card also shows a play/pause button, a scrub bar and the time. To jump to a point in the video, drag the scrub bar and let go.

The loop button switches between looping and playing once. It is lit while the video loops. If the video is set to go on to the next file in its playlist, clicking the loop button makes the video loop instead.

A looping video starts muted. A video that plays once starts with sound. The speaker button mutes and unmutes the video, and the slider below it sets the volume.

These controls don't take keyboard focus, so the arrow keys still step through slides after you click them.

An image or video with a different shape from the screen either fills the screen or shows whole with black bars. Filling the screen crops the edges. To choose for one file, right-click it in the media pane, open **Scaling**, and pick **Fill** or **Fit**. The change shows at once, even if the file is live. On **Default**, an image follows **Still scaling** in Settings > General, and a video fills the screen.

When a media item in the service goes live, it changes only the background. The text on screen stays.

### Grid and list in the media pane

Two buttons above the files, on the right, switch the media pane between a grid and a list. The list shows one file per row, with its name, size, length and video format. In the grid, a slider sets the thumbnail size. In either view, if a name or detail doesn't fit, hover over the file to read it.

Clicking, right-clicking, dragging and pressing Delete work the same in both views. In Show mode, clicking a file puts it on screen, and the file's tooltip says so. If black, the logo or a test pattern covers the audience output, the file appears only after you turn that off. In the other modes, a click only selects the file. Visualis remembers the view and the thumbnail size on this Mac. It uses them for All Media and every playlist.

### Media playlists

A playlist holds the images and videos for one purpose, such as "Announcements", in the order you'll use them. A file can be in several playlists.

- To open a playlist, click the button at the top of the media pane and pick one. The button reads **All Media** at first. The same menu creates, renames and deletes playlists. Deleting a playlist doesn't delete its files.
- To add a file, right-click it, choose **Add to Playlist**, then pick a playlist or **New Playlist…**. If you import files while a playlist is open, the app adds them to the end of that playlist.
- To change the order, drag a file onto another one to put it in that place. You can also right-click the file and choose **Move Earlier** or **Move Later**. You can't change the order while the filter has text.
- To remove a file from the open playlist, right-click it and choose **Remove from Playlist**. The file stays in the library. You can also click the file and press Delete (⌫), but in Show mode the click puts the file on screen. To delete it from the library, right-click it and choose **Delete from Library…**.

To step through a playlist by hand, open it and click a file in Show mode. Then click the previous and next buttons on the **Background** card, choose **Live > Next Background** or **Live > Previous Background**, or press ⌘→ or ⌘←. After the last file, the playlist returns to the first. Stepping to a file does the same thing as clicking it, so it also brings back a cleared background. If a file is missing or won't play, Visualis skips it and shows a banner that names the file. You can also set keys or MIDI cues for **Next Background** and **Previous Background** in Settings > Mappings.

### Announcements that play on their own

A playlist can show its files one after another. For example, it can show announcements before the service.

1. Put the files in a playlist, in order.
2. Open the playlist. Click the playlist button and choose **How Long Stills Stay Up…**, then enter a length. To set the length for one picture, right-click it and choose **Stays Up**.
3. If the playlist has videos, right-click each one and choose **When It Ends**, then **Next in Playlist**.
4. In Show mode, click the first file in the open playlist.

After the last file, the playlist starts again from the first. The playlist stops advancing at a picture set to **Until Replaced** or a video set to **Hold the Last Frame**. The picture, or the video's last frame, stays up. Files that you click in **All Media** don't advance on their own.

While the playlist runs, the **Background** card shows the next file. For a picture, the card also shows the time left and a pause button.

- To stop the playlist, pause it, pick another background, or click **None**. A slide with its own background also stops the playlist. A slide without one leaves the playlist running behind the text.
- If you clear the background, the playlist waits. When you show the background again, a picture gets its full time.
- If you mute a video, only that video is muted. The next one starts with sound, unless it loops.
- Black and the logo don't stop the playlist.
- If a file is missing or won't open, Visualis skips it. A banner above the panes names the file.

### Slides that move on their own

An item in the service can move through its slides by itself. For example, an imported deck of announcements can loop before the service.

1. Right-click the item in the service and choose **Slide timer…**.
2. Enter how long each slide stays up, from 1 second to 1 hour.
3. Under **After the last slide**, pick **Stay**, **Start over** or **Next item**, then click **Save**.
4. In Show mode, click the item's first slide.

A clock on the item's header shows that the item has a slide timer. Point at the clock to read the setting. While the item is live, the bottom of the right rail shows what happens next, such as "Next slide in 0:07".

- To pause the slide timer, click the pause button beside that text. Click the button again to resume. You can also give **Play/Pause Slide Timer** a key or a MIDI cue in Settings, under Mappings.
- You can still use Next and Previous or click a slide. The slide you go to gets its full time. If you paused the slide timer, it stays paused until you click play or go to another item.
- If you clear something, or put up black, the logo or a test pattern, the slide timer waits. The right rail shows "Waiting". When you show it again, the slide gets its full time.
- To continue after you clear the text, click a slide.
- If you set the background to **None**, it stays off while the slides move, unless a slide has its own background. The service's default background comes back when you go to a slide yourself.
- **Next item** starts the next item in the service. That item moves on its own only if it has its own slide timer. At the end of the service, the last slide stays up. If you then add an item after it, the right rail shows "Paused" until you click play or go to a slide.
- Once you scroll Show or pick another item, slides that move on their own leave Show where it is until you go to a slide yourself. The same happens when you add or link an item and Show scrolls to it.
- To show one slide for a longer or shorter time than the others, right-click it in Show mode and choose **Time on Screen…**. Its tile then shows a small clock and the time, such as "0:20". If a section repeats in a song, every repeat uses the same time. To undo this, open **Time on Screen…** again and click **Same as the Others**.
- If you add, move or delete slides, or import the deck again, check those times. A time stays with the slide's place in its section or deck and doesn't move with the slide.
- To remove the slide timer, open **Slide timer…** again and click **No Slide Timer**. This also removes any times you set for single slides.

## Bible translations

Visualis comes with KJV, BSB, WEB and LSV. You can install another translation, such as one in your church's second language, if it's in the public domain or has an open license.

1. Find a translation on [eBible.org](https://ebible.org/find/) and download its **USFX** file. The download is a zip file, and you don't need to unzip it. If your browser has already unzipped it, use the file whose name ends in `_usfx.xml`.
2. Open Settings (⌘,) and choose **Bibles**. Then choose **Install Translation…** and pick the file.
3. Type an abbreviation and a name, and choose the reason your church may use the translation. If the file includes a copyright notice, the window shows it. If the translation has an open license, copy the attribution that the license asks for. Visualis shows the attribution on the slides.
4. Choose **Install**.

You can then use the translation like the others. You can make it the default, choose it for a reading, show it beside another translation, and search in it.

- Don't install translations such as the CSB and NLT from a file. They need their publisher's permission. Get them from API.Bible, as described below, or paste a passage into a reading.
- Visualis installs only the 66 books that the bundled translations have. You can also install a file that has only the New Testament. If a reading needs a book that the translation doesn't have, the reading shows your fallback translation, and the pre-service check tells you.
- Verse numbers come from the file. Some translations number a few verses differently from the KJV, so check any reading that shows two translations side by side.
- Search needs spaces between words. In a language written without them, such as Chinese or Japanese, most searches find nothing. Type the reference instead.
- You can't use an installed translation as the fallback.
- If another program is using the text of an installed translation, a reading that Visualis hasn't loaded yet shows your fallback translation. It changes by itself once Visualis can read the text. Readings that are already loaded, or live, don't change.
- To replace a translation with a newer file, install the new file with the same abbreviation. To remove a translation, choose **Remove…** beside it. Neither action changes a reading that's live.
- Backups and exports don't include the text of an installed translation. If you restore a backup on another Mac, the Bibles page says that the translation isn't installed there. Install it again from its file.

### CSB, NLT, NKJV and others from API.Bible

Visualis gets these translations from the internet with your church's own free key.

1. Make an account on [api.bible](https://api.bible) and choose your translations there. The free plan allows three copyrighted ones.
2. Open Settings (⌘,) and choose **Bibles**. Under **API.Bible**, paste the key and choose **Save**.
3. Choose **Choose translations…**, tick the ones you want, and choose **Save**.

You can then use them for readings, and you can make one of them the default.

- Visualis gets the text ahead of time, for the open service and for the services of the next 14 days. Connect the Mac to the internet some time before the service. You don't need the connection during the service.
- If a passage isn't on this Mac yet, its reading shows your fallback translation with a warning. The pre-service check lists it too.
- If you look up a passage in search, Visualis gets it then. **Show live** is off until the text arrives. If that takes more than a few seconds, the row offers a translation that is already on this Mac.
- While your default translation is one from API.Bible, searching for words in verses uses your fallback translation.
- A reading that's live never changes by itself. If its text arrives while it's live, you see the text the next time you take the reading live.
- To get a service's passages again, open the service's menu and choose **Refresh scripture**.
- Visualis gets each passage again after two weeks, and never shows text that is more than 30 days old.
- To stop using a translation, choose **Choose translations…**, untick it, and choose **Save**. This also works without a key or the internet.
- Backups and exports don't include this text. To use these translations on another Mac, save the key there.
- A printed service has at most 100 verses from API.Bible. A line on the page says where the text stops.

## Props

A prop is a picture or a few words that stay on the audience's screen while the slides change under it. Examples are the church logo in a corner, "Text GIVE to 12345", or a call for a child's parent. Your saved props are in the right rail, under **Props**.

- To save a prop, click **+**, name it, and pick **Text** or **Picture**. Pictures come from the media library, and a prop can't be a video. A PNG keeps its transparent background. Choose the size and one of nine places. The preview shows the result. The audience doesn't see the prop yet.
- To put a prop on the screen, click it. To take it off, click it again. You can have several props on the screen at once. If two overlap, the one lower in the list is on top.
- Changing the slide, item or service never puts a prop on the screen or takes one off. **Clear Props** and **Clear All** both take every prop off. Black and the logo hide the props until you turn them off.
- To edit, move or delete a prop, click **…** or right-click the prop. If you edit a prop that's on the screen, the screen changes when you save. If you delete a prop that's on the screen, Visualis asks you to confirm first.
- If a picture is missing or can't be loaded, the audience sees nothing in its place. The prop's row says what went wrong.

Props show only on the audience output and in pictures of it, such as the preview and the audience box in a stage template. The livestream output doesn't show them.

## Macros

A macro runs several commands with one click, key or MIDI cue. For example, "Sermon Start" can set the background, change the stage layout, start a stage timer and show the logo prop. Your saved macros are in the right rail, under **Macros**.

- To save a macro, click **+** and name it. Click **Add Step** for each command, up to 20. The screens don't change while you make or edit a macro.
- To run a macro, click it. Visualis applies the steps in list order, and they all reach the screen together. It skips any step that has nothing to do. The macro's row briefly says **Ran** or **Nothing to do**.
- A macro sets things and never toggles them. Its steps include **Show Black** and **Remove Black or Logo**, but not **Black**. Running a macro again gives the same result, unless it has a Next, Previous or **Go to Group** step. **Go to Group** goes to the next group with that key, such as Verse 2 after Verse 1.
- To run a macro from a key or a MIDI cue, open Settings, then Mappings. Add a row, choose **Run Macro**, and pick the macro.
- To edit, move or delete a macro, click **…** or right-click the macro. If a key, a MIDI cue or a slide in a service runs the macro, Visualis asks you to confirm before deleting it.
- If a step names something you deleted, such as a prop, the macro's row says so. The other steps still run.

A slide in a service can also run a macro when the slide goes live. For example, the first sermon slide can start the sermon timer.

- To choose a macro for a slide, right-click the slide in Show mode, choose **Run Macro**, and pick the macro. The slide then shows a small lightning bolt. Point at the lightning bolt to read the macro's name. To remove the macro from the slide, choose **None** in the same menu.
- The macro runs each time you or the slide timer go to the slide from another slide. It doesn't run when you click the slide while it's already live, edit the slide, or choose the macro for it. It also doesn't run when Visualis restores the screen after a crash.
- The slide and the macro's steps appear on the screen at the same time. If both set the background, the screen shows the macro's background.
- If the macro goes to another slide that also has a macro, the second slide's macro doesn't run.
- The macro belongs to the slide's place in this service. The same song in another service doesn't run it. If a section repeats in a song, every repeat runs the macro. If you add, move or delete slides, or import the deck again, check that the right slide has the macro.
- If you delete the macro, the slide still goes live but runs nothing. The slide's menu shows the macro's name with "(missing)".

## Template size

By default a template fills the audience output, whatever shape the screen has. A template made for a 4:3 projector therefore gets wider boxes on a 16:9 screen, and its lines and readings can break in other places.

To keep a template the same shape on every output, open its **Template** tab in Theme mode and pick the shape under **Size**. The default is **Audience output**. You can't change the size of a built-in template, so duplicate it first. A lower third has no size and always fills the output.

- On a screen of another shape, the template's boxes are in the middle, as large as they fit. The background still covers the whole screen, and so does the picture of a presentation slide.
- When you change the size, each box keeps its place and size relative to the template, so it looks wider or narrower. If the template is on screen, the audience sees the change at once.
- On the screen, a shadow or a turned box can reach past the template's edge. The canvas in Theme and Edit modes ends at that edge, so it doesn't show that part.
- A reading is split into slides for the size of its own template. If its reference comes from another template, that template's size doesn't matter.

## Transitions

Each template sets one transition for its text and one for its background. Both are a cut unless someone changed them in Theme mode.

To override them, use the **Text** and **Background** buttons at the bottom left of Show mode. Click a button, then pick a transition and a length. The choices are **Cut**, **Fade**, **Dip** and **Push**. **Dip** fades out, then fades in. **Push** moves the new content in from the right.

The override applies to everything that goes live next on that layer. It replaces each slide's own transition. The button stays highlighted while the override is on. The override stays on, even when you open another service, until you pick **Template** or quit Visualis. **Template** goes back to each slide's own transition, and Visualis starts on **Template** each time it opens.

## Stage output

The stage output shows the musicians and the speaker what comes next. For example, it can show the current and next slide, the speaker notes and a clock. The stage template sets what it shows.

- To change the stage template, open Settings, choose Displays, and pick one under **Stage template**.
- To edit the stage template in use, click **Edit Stage…** in the toolbar. The template opens in Theme mode, and the stage output stays on or off as it was. In a narrow window, the button may show only its icon, a screen with a pencil. You can't edit a template marked "(built in)". Instead, click **Duplicate** next to **Stage** in the list and edit the copy. Then pick the copy under **Stage template**. When you edit the template in use, the stage output shows each change as you make it.
- To design a stage template for a screen of another shape, such as a 4:3 monitor, open the **Template** tab in Theme mode and pick the shape under **Size**. The stage output centers the layout on the screen and makes it as large as it can without cropping. The layout's background color fills the rest of the screen. When you change the shape, your boxes keep their position and size relative to the layout, so they look wider or narrower. The default is **Stage screen**, which makes the layout fill any screen.
- To see a stage template in the operator window, pick it in the menu above the **Live Output** preview. This changes only the preview, not the stage output.
- Black and the logo never cover the slides on the stage output. A box in the stage template that mirrors the audience output shows black or the logo, as the audience sees it.

### A video's time left

The stage can show how much of the video on screen is left, such as `1:42`, so the people on stage know when to walk on. The built-in Default template doesn't have a box for this. To add one to your own stage template, open **Edit Stage…**, click **+** (Add box), then pick **Video time left**.

- Only a video that plays once has a time left. The box stays empty for a looping video, because it never ends. To make a video play once, click the loop button on the background card.
- The time stops while the video is paused. It updates when you drag the scrub bar and let go.
- Black and the logo don't stop the video, so the time keeps counting. If you clear the background, the box goes empty.

### How long an item has run

The stage can show how long the live service item has run and how long it was planned to run, such as `3:10 / 5:00`. The time starts when the item goes live, so you don't start anything. The built-in Default template doesn't have a box for this. To add one to your own stage template, open **Edit Stage…**, click **+** (Add box), then pick **Item time**.

- The planned length comes from Planning Center. To set another one, right-click the item in the service and pick **Planned length…**. Your length stays when you update the service from Planning Center. To go back to Planning Center's length, use the button in the same window.
- An item with no planned length shows only the time it has run.
- Past the planned length, the time keeps counting, such as `5:12 / 5:00`.
- If you go back to an item within a minute of leaving it, its time continues as if you never left. The item you went back from starts over the next time it goes live, so an accidental Next doesn't count.
- If you go back to an item after more than a minute, its time starts over.
- Clearing the outputs, black and the logo don't stop the time. Neither does showing a library song or a looked-up passage.
- An item with no slides can't go live, so the item before it keeps counting. An example is a "Welcome" from Planning Center that you haven't filled in.

### Stage messages

A stage message is a short note to the people on stage, such as "Wrap up". It shows only on the stage output, never on the audience or livestream output. The saved messages are at the bottom of the right rail, under **Stage Messages**.

- To save a message, click **+** and type it. **Clock** adds `{clock}` to the text, which shows the time on the stage. **Timer** adds `{timer}`, which shows the stage timer that's running, or `--:--` when there is none. **Clears** sets whether the message goes away after a set time or stays until you clear it.
- To show a message, click it. It replaces any message that's already up. The list highlights the message that's up, and the bottom of the rail shows it too.
- To clear the message, click **Clear** at the bottom of the rail. The message stays up through Clear All, black, the logo, a new slide or a change of service.
- To edit, move or delete a message, click **…** next to it, or right-click it. If you edit a message that's up, the stage shows the change at once. If you delete a message that's up, it stays up until it clears, either when you clear it or when its set time runs out.

The message shows in the stage template's Message box, which also sets the message's look and the clock's format. If the template has no Message box, or the box is hidden, the message doesn't show and the rail tells you why. The rail also says "Not on stage" while the stage output is off or has no display. The built-in Default template has a Message box. To add one to your own template, click **Edit Stage…** in the toolbar.

### Stage timers

A stage timer shows the people on stage how much time is left, or how long something has run. Like a stage message, it shows only on the stage output. The saved timers are in the right rail, under **Stage Timers**.

- To save a timer, click **+**, type a name and choose how it counts. **Count down** starts from a length, such as 30 minutes. **Until a time** counts down to a time of day, such as 10:00 AM. **Count up** starts from 0:00.
- To start a timer, click it. It replaces any timer that's already up. Past zero, a countdown keeps going and shows how far over it is, such as `-0:15`.
- To pause, restart or clear the timer, use the buttons at the bottom of the rail. You can't pause or restart a timer that counts down to a time of day. Clear All, black, the logo, a new slide or a change of service doesn't stop the timer.
- To edit, move or delete a timer, click **…** next to it, or right-click it. If you change how a running timer counts, it starts again. If you delete a timer that's up, it stays up until you clear it.

You can start a timer that counts down to a time of day up to an hour late, and it still uses today's time. For example, a 10:00 timer started at 10:02 reads `-2:00`. If you start it more than an hour late, it counts down to the same time tomorrow.

The timer shows in the stage template's Timer box. The built-in Default template has a Timer box next to the clock. Your own templates don't have one until you add it in **Edit Stage…**. If the timer doesn't reach the stage, the rail tells you why.

## Masks

A mask keeps the edges of an output black. Use one when the projector spills onto the wall, or when the screen is round or has rounded corners. The audience and stage outputs can each have their own mask. The livestream can't have one.

To set up a mask in the room:

1. Open Settings (⌘,), choose Displays, and scroll down to **Test pattern**. Pick **Focus grid** and the output.
2. Scroll back up to that output. Under **Mask**, pick **Rectangle**, **Rounded** or **Ellipse**.
3. Watch the screen while you change **Left**, **Right**, **Top** and **Bottom**. Stop when no light falls beside the screen. Each value is how much the mask cuts off on that side, up to 45%. For **Rounded**, **Corners** sets how round the corners are.
4. Close Settings. The test pattern ends and the mask stays.

- The mask covers everything on that output, including backgrounds, props and the logo. It doesn't move or shrink the slide. To keep the words inside the mask, make the boxes in the template smaller.
- The mask stays until you pick **Off**, even after **Clear All** or a restart. Visualis saves it on this Mac, not in the library, so another Mac needs its own mask.
- **Off** keeps the sizes for next time. **Reset** sets the sides back to 0% and the corners to 10%.
- The **Live Output** preview shows the audience's mask while something is live. Slide tiles, editors and exported pictures don't show it.

## Song usage report

If your church reports the songs it uses to CCLI, choose **File > Song Usage Report…** to see the list. Visualis records a song once its lyrics have been on the audience display for 10 seconds in total. It doesn't record a song while the audience output is off, has no display, or is under black or the logo. A song counts once per service per day, however often you show it. A day runs from 4 a.m. to 4 a.m., so a Christmas Eve service that goes past midnight counts as one day.

- The report starts with the last six months. To change the dates, type them under **From** and **to** in the form 2026-12-20, and press Return.
- If a song is marked **No CCLI number**, look up its number and type it in the song's **CCLI #** field in Edit mode. The report then shows the number for past uses too.
- Click a song to see its uses. If it came up more than once that day in the same service, the use shows the first and last times, such as "8:15 AM, last at 10:20 AM". It still counts once.
- To remove a use, click the trash button next to it. This removes the song for that whole day in that service. After a rehearsal, remove only the songs you didn't also show in the service. If you remove one before the service and then show it for 10 seconds, it counts again.
- To save the list, click **Save as CSV…**. You can open the file in Numbers or Excel. It's a plain list for you to copy from, not a CCLI file format. Visualis doesn't send it anywhere.
- Backups include these records, and so does **File > Export Library…**. To move the records to another Mac, export the library and import that folder on the other Mac. If the other Mac already has a record for the same song, service, and day, it keeps its own record. If both Macs imported the same Planning Center plan themselves, Visualis treats it as two services and a song shown on both Macs counts twice, so remove the extra uses.

## Printing

You can print a service's order for the team, or a song's words for a singer.

1. In the sidebar, right-click the service or song and choose **Print…**. You can also press ⌘P. In Show mode, it prints the open service. In Edit and Reflow modes, it prints the song you're editing.
2. For a service, turn on **Include the words** to print the words of its songs, readings and text items after the order.
3. Click **Open PDF**. The PDF opens in Preview. Print it there with ⌘P, or save a copy.

The arrow keys, Space and the clicker still control your slides while Visualis makes the PDF. To stop making the PDF, choose **Cancel** or press Esc.

While Preview is in front, the keys and the clicker control Preview, not your slides. Click the main Visualis window before you go on with the service.

- A song in a service prints in the order it plays that day. The order is listed first, then each group's words print once below it.
- A song from the Songs list prints in its default arrangement. Any groups that arrangement leaves out print last.
- If you added your own text to a slide in one of its theme's boxes, such as a second language, it prints after that slide's lyric. Text that belongs to the theme doesn't print.
- A reading in two translations prints only the first one.
- Song credits and a reading's Bible translation always print with the words. Speaker notes, stage notes and Planning Center descriptions never print.
- If something is missing from the PDF, the dialog stays open after the PDF opens and tells you what. It names:
  - a song that's no longer in the library
  - a song with no lyrics to show
  - a reading that can't be shown or is cut short
  - a song or text item that's too long to show
  - a song whose newest typing isn't saved yet, such as typing in Reflow that you haven't applied
- Visualis deletes each PDF a day or more after making it. To keep one, save it from Preview.

## Giving a service or a song to another Mac

You can export a single service, song, presentation or template, along with the files it uses.

1. In the sidebar, right-click the service, song or presentation and choose **Export…**. To export a template, open it in Theme mode and choose **File > Export Template…**. You can't export the built-in templates, because every Mac already has them.
2. Pick a folder, such as one on a USB drive. Visualis makes a new folder inside it, named after the item. The new folder for a service holds its songs, presentations, media, backgrounds and templates.
3. To keep working during the export, choose **Hide**. A banner shows that the export is running and tells you when it's done. While the dialog is open, the arrow keys, Space and the clicker still control your slides. Return and ⌘1 to ⌘4 work again after you hide it. You can also hide the export when you use **File > Export Library…**.
4. On the other Mac, choose **File > Import Library…** and pick the new folder.

Before you export, check what the other Mac will and won't get:

- The import doesn't change items that the other Mac already has. If you change a song and export it again, the other Mac keeps its old version.
- The export includes Bible text that you pasted into a reading, but no other Bible text. Set up or install the same translation on the other Mac. Otherwise, the reading shows its fallback translation.
- A service or presentation goes with its speaker notes and Planning Center details, including those of items you deleted from the service.
- If a song is live, what you type in Reflow waits until you apply it. The export leaves out typing that is still waiting, and the report names the song. Apply the typing, then export the song again.
- The export leaves out props, macros, stage messages, stage timers, media playlists, slide labels and song usage records. A slide keeps the name of its label but loses the color. A slide that runs a macro runs it on the other Mac only if that Mac got the macro from **File > Export Library…**. A macro you made there with the same name doesn't count, so choose it again with **Run Macro**. To include everything the export leaves out, choose **File > Export Library…** instead.

## Exporting slides as pictures

You can save the slides of a service, a song or a presentation as pictures. You can then post them online or use them in another program.

1. In the sidebar, right-click the service, song or presentation and choose **Export Slides as Images…**.
2. Pick a folder. Visualis makes a new folder inside it, such as **Visualis Slides Sunday**, and saves each slide there as a PNG file. The files are numbered in slide order.
3. To keep working during the export, choose **Hide**. A banner shows the progress and tells you when the export is done.

What the pictures show:

- Each picture shows the slide and its background as the audience would see them. Props, stage messages and logos are left out.
- A video background shows its first frame. A slide with no background is on black.
- The pictures have the shape of your audience output and are 1080 pixels high. On a widescreen display, that is 1920 × 1080.
- Disabled slides are left out.
- In a service, a chorus is exported each time it plays. A song from the library exports each part once.

Keep the Visualis window visible until the export is done. macOS doesn't draw a window that is minimized or completely covered, so the export waits until the window is visible again. After five minutes, Visualis stops waiting and lists the slides it couldn't draw.

An export doesn't change anything on the outputs, so you can run it during a service.

## When something goes wrong

### An output is black

Check these in order:

1. **Black or the logo is on.** The **Black** or **Logo** button is red. Press the same key again, or take the next slide live. If the Logo button reads **Logo Missing**, the logo's file is gone, so the audience output shows black. Fix it in Settings, under General, after the service.
2. **The output is turned off.** The **Audience** or **Stage** button in the toolbar is amber and reads "Off". Click it, or press ⌘⇧1 for the audience output or ⌘⇧2 for the stage output.
3. **Everything is cleared.** The preview says **Output Clear** (when the menu above the preview is set to the audience). Take a slide live, or click **Show Bg** to bring the background back.
4. **The background file is missing or won't play.** A banner above the panes says so. Choose another background with **Choose…**.
5. **A mask hides part of it.** If the edges are black while a slide or background is live, open Settings, choose Displays, and look under **Mask** for that output. Pick **Off** to remove it. Black bars around one picture or video come from its **Scaling** instead.
6. **Visualis looks fine.** If the preview shows the slide and the **Audience** button is green, Visualis is sending the picture. Check that the projector or TV is on, that it is set to the right input, and that its cable is plugged in.

### A display is unplugged

The other outputs keep running. A banner tells you which output stopped, for example "Stage isn't showing: its display isn't connected." When you plug the display back in, a banner says "Displays are reconnecting…", and the output returns to that display on its own. If it doesn't, click **Displays…** in the banner and check which display the output uses. Then close Settings, so the keys and the clicker work again.

If a banner says "Identical displays", two displays report the same name, so Visualis may mix them up. Click **Displays…** and check that each output is on the right display. If they are, click **They're right**.

### Visualis froze, quit or crashed

1. Open Visualis again. If it's still open but doesn't respond, first press ⌥⌘Esc, choose Visualis and click **Force Quit**.
2. Visualis reopens on the slide and background that were live. If black or the logo was on, it stays on. If a stage message was up, it comes back unless its time has run out. If a stage timer was up, it also comes back, and it counts the time Visualis was closed. Any props that were on the screen come back too. If the live item has a slide timer, the slide timer comes back paused. To start it, click play at the bottom of the right rail or go to a slide. You also see a banner that starts with "Visualis didn't quit normally last time". The banner names the slide Visualis reopened on and says if a stage message, a stage timer or a prop is still on the screen.
3. Check the preview, then click **OK** on the banner and carry on.

If the banner says the live slide "wasn't restored", the slide stays off. Only the background and any stage message, stage timer or props come back. If black or the logo was on, the output comes back as black. To go live again, click the slide you need.

If you had turned an output off, it comes back on after a restart. Turn it off again if you need to.

If Reflow was holding your typing, it reappears in Reflow on the same song. Visualis doesn't show it on screen until you click **Apply**. It saves it when you click **Apply**, when the song goes live and then stops being live, or when you type more in that song while it isn't live.

### A tile has a cloud mark

The file is safe in iCloud, but it isn't on this Mac yet. When the library is in a folder that iCloud syncs, macOS removes files from the Mac to save space. The mark disappears when the file is back on this Mac. You don't need to import or relink the file.

Hover over the mark to see the status:

- **"… is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."** Give each service a date so that Visualis downloads its files in time. Visualis starts with the files that your templates and the services of the next two weeks use. It downloads those even while something is live. If macOS removes a file again after that, the file stays in iCloud until one of those templates or services needs it.
- **"… couldn't be downloaded from iCloud. Check the internet connection."** Connect this Mac to the internet. Visualis tries again every 10 minutes. While something is live, it tries again only for files that those templates and services use.
- **"… There isn't enough free space on this Mac."** Delete files you don't need from this Mac. Visualis keeps 10 GB free.

If you pick a background that is still in iCloud, the **Background** section says **Downloading (iCloud)**, and Visualis keeps showing the current background. If the download takes more than 10 seconds, a banner tells you. Pick the background again a little later, or choose another one.

To prevent this, move the library out of the synced folder. The next section explains how.

### Visualis says the library is in a synced folder

The library is in a folder that iCloud or another cloud service, such as Dropbox, keeps in sync. If iCloud syncs your Desktop & Documents folders, the Documents folder is a synced folder. The cloud service can remove media files from this Mac to save space. It can also damage the library file while Visualis uses it.

You can still run a service with Visualis. Move the library when you have time:

1. Quit Visualis.
2. If another Mac uses the same library through the cloud service, this step removes the library from that Mac too. In Finder, move the whole library folder to a place that isn't synced, such as your home folder. The banner names the library folder, and Settings shows it under General. By default it's called **Visualis**. Wait until Finder has finished.
3. Start Visualis. It says **Library not found**. If the folder it shows is where the library is now, click **Use This Folder**. Otherwise, click **Choose Another Folder…** and pick the library folder. Don't click **Start an Empty Library Here**. That starts a new library with nothing in it.

If Visualis opens without saying **Library not found**, Finder copied the folder instead of moving it. It does that when you drag a folder to another drive. Before you edit anything, open Settings, choose General, click **Change…** and pick the new folder. Then rename the old folder so nobody uses it by mistake.

Visualis never moves the library itself.

To hide the banner, click **Dismiss**. Visualis won't show the banner for that folder again, but Settings still shows the message under General. If something is live when Visualis finds the synced folder, the banner waits until the next time you start Visualis.

### Settings says your mappings or groups are damaged

Visualis uses the built-in mappings or groups until you fix the damage. Whatever is live stays as it is.

1. If you have a backup from before the damage, restore it in Settings, under Backup. This brings back your own mappings or groups.
2. If you have no good backup, click **Start Over…** beside the message in Settings, under Mappings or Groups. Under Mappings, this replaces all your mapping profiles with one default profile. Under Groups, it replaces the whole group list with the built-in one. You can then change them.

Visualis keeps the damaged copy in the library's `library.sqlite` file. It is in the `setting` table, under a name such as `group_list.damaged.2026-12-25 10:42:07.315`. Backups include the damaged copy, but **File > Export Library…** doesn't.

## All keys

These are the default keys. Settings, under Mappings, can change the Show mode keys, so check there if a key does something else.

### In Show mode, when you aren't typing

| Key | Action |
| --- | --- |
| Right Arrow, Down Arrow, Space, Page Down | Next slide |
| Left Arrow, Up Arrow, Page Up | Previous slide |
| Return | Take the item selected in the sidebar live. If that item is already marked **LIVE** or **STREAM**, Return does nothing, unless a test pattern covers the audience output. |
| Shift + letter | Next group with that hot key |
| Esc | Clear All |
| C | Clear Text |
| B | Clear Bg |
| . (period) | Black |
| F12 or L | Logo |
| ⌘ Right Arrow / ⌘ Left Arrow | Go to the next / previous background in the playlist that you started the background from. Settings can't change these two keys. |

### In every mode

| Key | Action |
| --- | --- |
| ⌘⇧1 / ⌘⇧2 | Turn the audience / stage output off or on. ⌘⇧1 asks first while the audience sees something. |
| ⌘1 / ⌘2 / ⌘3 / ⌘4 | Show / Edit / Reflow / Theme mode |
| ⌘F | Search |
| ⌘T | Choose the next Bible translation for the passage you're typing, in the search box or in **Scripture…** in the service's add menu. |
| ⌘Return | In Reflow mode, apply the typing that Visualis is holding because the song is live. |
| ⌘, | Settings |
| ⌘N / ⇧⌘N | New service / new song |
| ⌘P | Print the open service in Show mode, or the song in Edit and Reflow modes. |
| ⌘I | Import a PowerPoint file. |
| ⇧⌘I | Import from Planning Center. |
| ⌘Z / ⇧⌘Z | Undo / redo. When you aren't typing, these keys act on the song in Edit and Reflow modes, and on the template in Theme mode. |
| ⌘X / ⌘C / ⌘V | Cut, copy or paste. While you type, these keys act on the text. When you aren't typing, they act on the selected slide in Show and Edit modes, and ⌘V pastes the slide after the selected one. In Theme mode, ⌘C copies the box that looks selected. ⌘X cuts a box only right after you click, paste or duplicate it. ⌘V pastes the box you copied. |
| ⌘D | Duplicate the selected slide in Show and Edit modes, or the box that looks selected in Theme mode. After you click a template or the empty slide in Theme mode, ⌘D duplicates the template. The Edit menu names what ⌘D will duplicate. ⌘D doesn't work while you type. |
| ⌘A | Select all. While you type, ⌘A selects all the text. When you aren't typing, it selects all the slides in Edit mode, or the current item's slides in Show mode. In Show mode, press ⌘A again to select the slides of every song in the service. |
| ⌘-click | Add a slide to the selection in Show and Edit modes, or take it out of the selection. In Show mode, a ⌘-click doesn't take the slide live. |
| ⇧-click | In Show mode, select every slide from the last one you clicked to this one. This doesn't take the slide live. In Edit mode, a ⇧-click does the same as a ⌘-click. |
| ⌥ Up Arrow / ⌥ Down Arrow | Move the selected item up or down in the service. This doesn't work while you type, or in Edit or Theme mode. |
| Delete (⌫) | Delete the last thing you clicked. This can be a service item, a slide, a template, a template's box, a song, media, a presentation, or a service. In Settings, it can be a mapping. In an open media playlist, Delete only removes the file from the playlist. Delete doesn't work while you type. |

Visualis asks you to confirm before it deletes anything, except:

- a mapping
- a template's box
- a service item that isn't live
- a file in an open media playlist, which stays in the library
- a slide in Edit mode, if deleting it doesn't change what's on screen

In Show mode, clicking a slide takes it live, so the Delete key, ⌘X, ⌘C, ⌘V and ⌘D ignore that slide. To delete or copy it, right-click it and choose **Delete** or **Copy**. A disabled slide can't go live, so you can click it and then use these keys. The keys also ignore slides you selected with ⌘A or a ⇧-click.

To change many slides at once in Show mode:

1. Press ⌘A to select the slides of the item you last clicked in the sidebar. If you haven't clicked one, ⌘A selects the slides of the live item. Press ⌘A again to select the slides of every song in the service. To select only some slides, ⌘-click the first one and ⇧-click the last one. To move the end of the range, ⇧-click another slide.
2. Right-click a selected slide and choose **Themes**, **Transitions…**, **Add Media Action…**, **Label** or **Disable**. If all the selected slides are in one song, you can also choose **Paste Text Style**. If all the selected slides are in one item, you can also choose **Run Macro**. If that item has a slide timer, you can also choose **Time on Screen…**.
3. To end the selection, click the × next to the slide count. Clicking a slide also ends the selection, and takes that slide live. Esc clears the screen as usual and keeps the selection.

Selecting slides never changes what's on screen. A slide's theme belongs to its song, so a theme change appears in every service that uses the song. If the selected slides are in one song, you can reverse the change with Undo in Edit mode. If they're in several songs, you can't undo the change, so Visualis asks you to confirm first. Readings, text items, presentations and media don't have a theme for each slide, so ⌘A and ⇧-click leave them out.

In Edit mode, click a slide before you use ⌘X, ⌘C, ⌘V or ⌘D. They do nothing while several slides are selected. No key cuts, pastes or duplicates a slide where that would change the slide on screen.
