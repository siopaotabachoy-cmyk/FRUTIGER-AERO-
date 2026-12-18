# FRUTIGER-AERO-

## Online rooms (all on the same relay, `python server.py`)

| Room | Button in game | What it is |
|------|----------------|------------|
| 0 | Public | A grass field with a camp. Rooms of 4. |
| 1 | Friends | Friends Camp: needs an account, the invite code and approval. Open-mic voice. |
| 2 | Donate Me | A grass field with 4 booths. No login. |

### Donate Me
- Stand in front of a free booth and press **A** to claim it. Write a sign (18 letters).
- Press **A** at your own booth to change the sign, change the roof colour (**Colour**), or **Close booth**.
- Press **A** at someone else's booth and type how many bubbles to give (1 to 500 at a time).
- Bubbles move with the same safe gift handshake as the Gift button, so none are lost or made twice.
- A booth shows its owner, its sign and how many bubbles it was given while it was open.
- Nothing needs to change on the server. Room 2 works with the existing `server.py` (voice is already blocked outside Friends Camp).
- Friends who are in Donate Me show up as "Donate Me" in your friends list and can be joined or invited.

## Language
- Settings has a language button at the top: **English** or **Filipino**. The choice is saved with the other settings.
- All the Filipino text is in `lang_fil.h` (one `{ "English", "Filipino" }` line per text, sorted by the English text).
  Texts without a line there simply stay in English. The game font has no accents, so write Filipino with plain letters (no n-with-tilde).

## Voice calls
- Aero PC -> Messenger -> open a friend's card (they must be in your room) -> **Call**.
- They get a question with **Answer** / **Decline**. While the call is on, the button says **End** (or **Stop** while it is still ringing).
- Call voice is sent as its own packet type (`NPK_CVOICE`), so **server.py needs no change**. The relay passes it to the room and every game ignores it unless it is meant for them.
- Open **Chat** during a call to see the **Mute** button.
- Calls work in every room except Friends Camp, which already has open voice.

## Frutiger Evil Aero (the other dimension)
- Walk onto the water of the pond under the Broken Globe (top left corner of the map). It glows faintly. You fall into **Frutiger Evil Aero**.
- The whole world turns into a smoky blood-orange world on fire (the water goes dark red, the grass turns to dead earth), a dark burning planet hangs in the sky, the pond glows, and the music changes to its own song, "Glass Skies (Wrong)" (made in code, nothing to add to the repo).
- Step on the pond again to come back. You land on the grass beside it each time.
- It only changes what you see and hear (other players are not moved). Going into a house, a grass-field room, visiting a friend or going to the title screen ends it.

