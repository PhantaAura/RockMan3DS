#include "callbacks_entity.h"
#include "controller.h"
#include "draw_env.h"
#include "entity.h"
#include "event_scene.h"
#include "fixed_point.h"
#include "flag_names.h"
#include "game_functions.h"
#include "game_globals.h"
#include "game_macros.h"
#include "game_records.h"
#include "gameplay_state.h"
#include "libgpu.h"
#include "main_controller_poll.h"
#include "main_draw_commands.h"
#include "menu_drawing_data.h"
#include "message_button_names.h"
#include "message_callback_tables.h"
#include "message_data.h"
#include "message_flags.h"
#include "message_format.h"
#include "message_functions.h"
#include "message_script_encoding.h"
#include "message_window.h"
#include "message_window_views.h"
#include "packet_tags.h"
#include "player.h"
#include "scalar_types.h"
#include "ps1_libgpu.h"
#include "sound_names.h"
#include "state_tables.h"

#define MESSAGE_MINUS 0x4F
#define MESSAGE_NUMBER_PADDING (g_englishVersion ? 0x50 : 0x4C)

void DrawMessageBoxes(void);

/* 0x80048A84 */
void UpdateMessageSystem(void)
{
    if (!g_screenWipeActive) {
        UpdateMessageBoxes();
        DrawMessageBoxes();
    }
}

/* 0x80048FD8 */
int FormatMessageInteger(int value, signed char *out, int noPadding)
{
    /* Writes font indices, not ASCII characters. */
    signed char digit;
    signed char started;
    signed char count;
    int divisor;
    int i;
    int remaining;
    divisor = 1000000;
    started = 0;
    count = 0;
    if (value >= 0) {
        i = 6;
        do {
            digit = (signed char)(value / divisor);
            value %= divisor;
            divisor /= 10;
            if (started) {
                *out++ = digit;
                count++;
            } else if (digit != 0 || i == 0) {
                *out++ = digit;
                count++;
                started = 1;
            } else if (noPadding == 0) {
                *out++ = MESSAGE_NUMBER_PADDING;
                count++;
            }
            remaining = i--;
        } while (remaining);
    } else {
        *out = MESSAGE_MINUS;
        count = 1;
    }
    return count;
}

/* 0x80048940 */
void ResetAllMessageBoxes(int clearAll)
{
    int box;
    int remaining;
    SetMessageGlobalModeFlags(0);
    SetControllerRepeatRates(15, 1);
    box = 4;
    do {
        ResetMessageBox((char)box, clearAll);
        remaining = box--;
    } while (remaining);
}

/* 0x80048470 */
signed char OpenMessageBox(signed char boxIndex, void *textTable, short message)
{
    MessageWindow *window;
    int32_t i;
    if (g_screenWipeActive != 0)
        return -1;
    if (boxIndex >= MESSAGE_WINDOW_COUNT)
        return -1;
    if (textTable == 0)
        return -1;
    if (boxIndex < 0) {
        i = MESSAGE_WINDOW_COUNT;
        while (i-- != 0) {
            window = &g_messageBoxes[i];
            if (window->flags == 0) {
                boxIndex = i;
                break;
            }
        }
        if (i < 0)
            return -1;
    } else {
        window = &g_messageBoxes[boxIndex];
        if (window->flags != 0)
            return -1;
    }
    window->textTable = textTable;
    window->flags = 0x10083;
    window->typingDelay = 1;
    window->x = 32;
    window->y = 176;
    window->columns = g_englishVersion ? 144 : 24;
    window->rows = 3;
    window->color = 0;
    window->baseColor = 0;
    window->prevColor = 0;
    if ((g_messageGlobalFlags & MESSAGE_MENU_STYLE) != 0) {
        window->flags |= MSGWIN_MENU_STYLE | MSGWIN_INSTANT;
        if ((g_messageGlobalFlags & MESSAGE_SHOP_LAYOUT) != 0) {
            window->flags |= MSGWIN_SHOP_LAYOUT;
            window->x = 28;
            window->y = 180;
        } else {
            window->color = 0;
            window->baseColor = 0;
            window->prevColor = 0;
        }
    } else if ((g_messageGlobalFlags & MESSAGE_SHOP_LAYOUT) != 0) {
        window->x = 24;
        window->flags |= MSGWIN_SHOP_LAYOUT | MSGWIN_INSTANT;
        window->y = 172;
    }
    window->boxPos.x = window->x - 7;
    window->boxPos.y = window->y - 3;
    window->boxSize.w = (uint16_t)window->columns * 12 + 3;
    if ((signed char)g_gameplayState.messageRubyEnabled != 0) {
        window->boxSize.h = window->rubyExtraRows * 19 + (window->rows - window->rubyExtraRows) * 16;
    } else {
        window->boxSize.h = (uint16_t)window->rows << 4;
    }
    window->boxSize.h += 7;
    ((MessageWindowBoundsWords *)window)->words.framePosition = ((MessageWindowBoundsWords *)window)->words.boxPosition;
    ((MessageWindowBoundsWords *)window)->words.frameSize = ((MessageWindowBoundsWords *)window)->words.boxSize;
    MessageBoxJumped(window); /* native UI */
    window->layer = 2;
    window->scrollY = 0;
    window->scriptReturn = 0;
    window->renderReturn = 0;
    ((MessageWindowData *)window)->talkAnimations.word = 0;
    SwitchToMessage(window, message);
    window->openPhase = 0;
    window->openStyle = 0;
    window->shade = 8;
    switch (boxIndex) {
        case 0:
            g_messageGlobalFlags |= MESSAGE_BOX0_OPEN;
            break;
        case 1:
            g_messageGlobalFlags |= MESSAGE_BOX1_OPEN;
            break;
        case 2:
            g_messageGlobalFlags |= MESSAGE_BOX2_OPEN;
            break;
        case 3:
            g_messageGlobalFlags |= MESSAGE_BOX3_OPEN;
            break;
        case 4:
            g_messageGlobalFlags |= MESSAGE_BOX4_OPEN;
            break;
    }
    return boxIndex;
}

/* 0x8004943C */
void DrawMessageBoxes(void)
{
    uint8_t command;
    uint8_t drawCommand;
    uint32_t i;
    ScreenRect rect;
    MessageWindow *window;
    uint32_t *packet;
    DR_TPAGE *texturePage;

    window = g_messageBoxes;
    for (i = 0; i < MESSAGE_WINDOW_COUNT; i++, window++) {
        uint32_t flags = window->flags;
        int windowDrawn = 0; /* native UI */
        if (flags != 0) {
            if ((flags & (MSGWIN_WAIT_BUTTON | MSGWIN_CHOICE | MSGWIN_BUSY | MSGWIN_IN_USE)) && (flags & 2)) {
                DrawMessageBoxCursors(window);
                packet = g_nextPacket;
                g_nextPacket += 3;
                SetDrawArea((DR_AREA *)packet, &g_screenModeDrawAreas[g_screenMode][g_drawBufferIndex].rectangle);
                addPrims(&g_currentDrawBuffer->orderingTable[window->layer], packet, packet);
                window->color = window->baseColor;
                window->shade = 8;
                window->render = window->pageStart + 2;
                window->penX = window->x;
                window->penY = GetMessageLineY(window, 0) + window->y;
                window->penY += SaveListLineShift(window, 0); /* save list */
                window->renderLine = 0;
                BeginMessageBoxText(window); /* native UI */
                DrawSaveListRowOut(window); /* save list */
#ifdef __3DS__
                // A corrupt script cursor must not walk thousands of glyphs into the next frame's storage.
                unsigned stepsLeft = 1024;
#endif
                while (window->render != window->script || window->renderReturn != window->scriptReturn) {
#ifdef __3DS__
                    if (!stepsLeft--) {
                        extern void elysium_logf(const char *, ...);
                        elysium_logf("WARN: message replay limit in window %d", i);
                        ResetMessageBox(window->index, 0);
                        break;
                    }
#endif
                    command = *window->render;
                    if (command < MESSAGE_COMMAND) {
                        if (command >= MESSAGE_TWO_BYTE_FIRST && command < MESSAGE_DOUBLE_HEIGHT_END) {
                            window->flags |= MSGWIN_DOUBLE_HEIGHT;
                        }
                        window->penX += EmitMessageGlyph(((uint8_t)(window->shade << 4 | window->color) << 19) |
                                                             ((window->penY & 0x1ff) << 10) | (window->penX & 0x3ff),
                                                         &window->render, window->flags, window->layer);
                    } else {
                        if (command == MESSAGE_END) {
                            ResetMessageBox(window->index, 0);
                            break;
                        }
                        if (command == MESSAGE_COMMAND) {
                            drawCommand = window->render[1];
                        } else {
                            drawCommand = command + 4;
                        }
                        g_messageDrawCommands[drawCommand](window);
                    }
                }
                FinishSaveListText(window); /* save list */
                if (window->frameSize.w < 4 || window->framePos.y < 4) {
                    rect.x = window->framePos.x + 1;
                    rect.y =
                        window->framePos.y + 3 + g_screenModeDrawAreas[g_screenMode][g_drawBufferIndex].rectangle.y;
                    rect.w = 0;
                    rect.h = 0;
                } else {
                    rect.x = window->framePos.x + 1;
                    rect.y =
                        window->framePos.y + 3 + g_screenModeDrawAreas[g_screenMode][g_drawBufferIndex].rectangle.y;
                    rect.w = window->frameSize.w - 2;
                    rect.h = window->frameSize.h - 3;
                }
                EndMessageBoxText(); /* native UI */
                windowDrawn = DrawMessageBoxWindowUI(window, 1); /* native UI */
                if (!windowDrawn) { /* native UI */
                packet = g_nextPacket;
                g_nextPacket += 3;
                SetDrawArea((DR_AREA *)packet, &rect);
                addPrims(&g_currentDrawBuffer->orderingTable[window->layer], packet, packet);
                texturePage = (*(DR_TPAGE **)&g_nextPacket)++;
                SetDrawTPage(texturePage, 0, 0, 0x1f);
                addPrims(&g_currentDrawBuffer->orderingTable[window->layer], texturePage, texturePage);
                } /* end of native UI */
            }
            if (!windowDrawn && !DrawMessageBoxWindowUI(window, 0) && (window->flags & (MSGWIN_OPEN | MSGWIN_ANIMATED))) { /* native UI */
                PrepareMessageWindowGeometry(window);
            }
        }
    }
}

/* 0x80048AB8 */
void ParseMessageScriptSegment(uint32_t code, uint8_t *base, short index, uint32_t flags)
{
    short pixelWidth = 0;
    int reading;
    signed char count = 0;
    signed char spacing = 0;
    uint8_t *start;
    uint8_t *end;
    uint8_t *cur;
    short x;
    short y;
    short savedX;
    short savedY;
    uint16_t palette;
    uint8_t furiganaCount;
    signed char offset;
    int layer;
    uint32_t *packet;
    uint32_t *ot;
    uint32_t link;

    start = base + MessageTextOffset(base, index); /* PS1 wrap */
    x = code & 0x3ff;
    y = (code >> 10) & 0x1ff;
    palette = (code >> 19) & 7;
    if (((code >> 19) & 8) != 0) {
        palette |= 0x50;
    } else {
        palette |= 0x80;
    }
    layer = 3;
    end = start;
    cur = start;
    reading = 1;
    while (reading) {
        if (*end < MESSAGE_COMMAND) {
            count++;
            if (*end < 107) {
                pixelWidth += g_optionFontGlyphWidths[*end];
            } else {
                pixelWidth += 12;
            }
            if (*end >= MESSAGE_TWO_BYTE_FIRST) {
                end++;
            }
            end++;
            continue;
        }
        switch (*end) {
            case MESSAGE_FURIGANA:
                count++;
                pixelWidth += 12;
                end++;
                if (*end >= MESSAGE_TWO_BYTE_FIRST) {
                    end++;
                }
                end++;
                furiganaCount = *end++;
                end += furiganaCount + 1;
                break;
            case MESSAGE_END:
                reading = 0;
                break;
            case MESSAGE_COMMAND:
                switch (end[1]) {
                    case MSGCMD_FINISH_INSERTED_TEXT:
                        reading = 0;
                        break;
                    case MSGCMD_MOVE_TEXT_X:
                        end += 3;
                        break;
                }
                break;
        }
    }
    switch (flags & 0xf) {
        case 0:
            break;
        case 3:
            x--;
            x += (120 - (g_englishVersion ? pixelWidth : count * 12)) >> 1;
            break;
        case 2:
            x += 119 - (g_englishVersion ? pixelWidth : count * 12);
            break;
        case 1:
            spacing = (120 - (g_englishVersion ? pixelWidth : count * 12)) / (count + 1);
            x--;
            x += spacing;
            break;
    }
    SetMessageTextAlignment(flags & 0xf); /* sharp letters */
    while (cur != end) {
        if (*cur < MESSAGE_COMMAND) {
            x += EmitMessageGlyph((palette << 19) | ((y & 0x1ff) << 10) | (x & 0x3ff), &cur, 0, layer);
        } else {
            switch (*cur) {
                case MESSAGE_FURIGANA:
                    cur++;
                    x += EmitMessageGlyph((palette << 19) | ((y & 0x1ff) << 10) | (x & 0x3ff), &cur, 0, layer);
                    furiganaCount = *cur++;
                    offset = *cur++;
                    if ((signed char)g_gameplayState.messageRubyEnabled != 0 && (flags & 0x10) == 0) {
                        savedX = x;
                        savedY = y;
                        x = x - 12 + offset;
                        y -= 6;
                        while (furiganaCount-- != 0) {
                            x += EmitMessageGlyph((palette << 19) | ((y & 0x1ff) << 10) | (x & 0x3ff), &cur,
                                                  MSGWIN_SMALL_GLYPHS, layer);
                        }
                        x = savedX;
                        y = savedY;
                    } else {
                        cur += furiganaCount;
                    }
                    break;
                case MESSAGE_COMMAND:
                    switch (cur[1]) {
                        case MSGCMD_FINISH_INSERTED_TEXT:
                            break;
                        case MSGCMD_MOVE_TEXT_X:
                            cur += 2;
                            x += (signed char)*cur++;
                            break;
                    }
                    break;
                case MESSAGE_END:
                    break;
            }
        }
        x += spacing;
    }
    SetMessageTextAlignment(0); /* sharp letters */
    ot = &g_currentDrawBuffer->orderingTable[layer];
    packet = g_nextPacket;
    link = *ot;
    packet[1] = 0xe100021f;
    packet[0] = link | 0x1000000;
    packet += 2;
    *ot = PACKET_ADDRESS(g_nextPacket);
    g_nextPacket = packet;
}

/* Continues the window with text `entry` of its text table: clears the answered flag and the choice, then starts
   that text's first page. */
/* 0x8004BD3C */
void SwitchToMessage(MessageWindow *window, short entry)
{
    int offset;
    window->flags &= ~MSGWIN_ANSWERED;
    offset = ((uint16_t *)window->textTable)[entry];
    window->pageStart = window->textTable + offset;
    window->flags &= ~MSGWIN_CHOICE_MASK;
    BeginMessagePage(window);
}

/* 0x8004899C */
int GetMessageBoxStatus(signed char slot)
{
    int status;
    int i;
    uint32_t boxFlags;
    status = 0;
    if ((uint8_t)slot < 5) {
        MessageWindow *windows = g_messageBoxes;
        i = slot;
        boxFlags = windows[i].flags;
        if (boxFlags & MSGWIN_IN_USE)
            status = 1;
        if (boxFlags & MSGWIN_ANIMATED)
            status |= 2;
        if (status != 0 && ((g_waitingMessageBoxes >> i) & 1) != 0)
            status |= 4;
    }
    return status;
}

/* 0x80048A10 */
void SetMessageGlobalModeFlags(signed char mode)
{
    g_messageGlobalFlags &= ~(MESSAGE_SHOP_LAYOUT | MESSAGE_MENU_STYLE);
    switch (mode) {
        case 1:
            g_messageGlobalFlags |= MESSAGE_MENU_STYLE;
            break;
        case 2:
            g_messageGlobalFlags |= MESSAGE_SHOP_LAYOUT;
            return;
        case 3:
            g_messageGlobalFlags |= MESSAGE_SHOP_LAYOUT | MESSAGE_MENU_STYLE;
            return;
    }
}

/* 0x80048420 */
void InitMessageBoxes(void)
{
    int i;
    for (i = 0; i < 5; i++) {
        MessageWindow *window = &g_messageBoxes[i];
        window->flags = 0;
        window->index = (uint8_t)i;
        window->script = 0;
        window->pageStart = 0;
        window->textTable = 0;
        window->renderReturn = 0;
        window->scriptReturn = 0;
    }
    g_messageGlobalFlags = 0;
    g_waitingMessageBoxes = 0;
}

#define CHOICE_COLUMN_WIDTH (g_englishVersion ? 2 : 12)

/* 0x8004C988 */
int MoveChoiceCursor(MessageWindow *window, int canCancel)
{
    uint8_t k;
    uint8_t decided = 0;
    uint8_t playSound = 1;
    if (!(window->flags & MSGWIN_CHOICE)) {
        window->flags |= MSGWIN_CHOICE;
        window->flags &= ~8u;
        k = (window->flags & MSGWIN_CHOICE_MASK) >> MSGWIN_CHOICE_SHIFT;
        window->flags = (window->flags & ~MSGWIN_CHOICE_MASK) | ((uint32_t)k << MSGWIN_CHOICE_SHIFT);
        k <<= 1;
        window->choiceColumn = window->script[k + 3];
        window->choiceLine = window->script[k + 4];
        if (window->flags & MSGWIN_LIST_MODE) {
            window->choiceCursorX = window->choiceTargetX = window->choiceColumn * 12 - 8;
            window->choiceCursorY = window->choiceTargetY = GetMessageLineY(window, window->choiceLine) + 7;
        } else {
            window->choiceCursorX = window->choiceTargetX = window->choiceColumn * CHOICE_COLUMN_WIDTH;
            window->choiceCursorY = window->choiceTargetY = GetMessageLineY(window, window->choiceLine);
        }
        window->choiceStepX = window->choiceStepY = 0;
        g_messageGlobalFlags &= ~MESSAGE_CHOICE_DECIDED;
        window->savedRepeatRates = (g_controller0RepeatRate * 256) | g_controller0RepeatDelay;
        SetControllerRepeatRates(15, 3);
    } else {
        /* Start does not confirm a choice in either version. */
        if (g_controller0.pressed & CONFIRM_BUTTON) {
            if (!(window->flags & MSGWIN_TYPING_SOUND)) {
                if (window->flags & MSGWIN_LIST_MODE)
                    playSound = 0;
            }
            if (playSound)
                PlaySound(SOUND_MENU_CONFIRM);
            decided = 1;
        } else if (canCancel != 0 && (g_controller0.pressed & CANCEL_BUTTON)) {
            window->flags = (window->flags & ~MSGWIN_CHOICE_MASK) |
                            (((uint32_t)window->script[2] << MSGWIN_CHOICE_SHIFT) & MSGWIN_CHOICE_MASK);
            if (!(window->flags & MSGWIN_TYPING_SOUND)) {
                if (window->flags & MSGWIN_LIST_MODE)
                    playSound = 0;
            }
            if (playSound)
                PlaySound(SOUND_MENU_CANCEL);
            decided = 1;
        }
        if (decided) {
            window->flags |= 8u | MSGWIN_ANSWERED;
            window->flags &= ~MSGWIN_CHOICE;
            window->color = window->prevColor;
            window->shade = 8;
            window->script += 2;
            k = *window->script++;
            window->script += k * 2;
            g_messageGlobalFlags |= MESSAGE_CHOICE_DECIDED;
            k = (window->flags & MSGWIN_CHOICE_MASK) >> MSGWIN_CHOICE_SHIFT;
            g_messageGlobalFlags &= ~MESSAGE_CHOICE_MASK((uint8_t)window->index);
            g_messageGlobalFlags |= (uint32_t)k << ((uint8_t)window->index << 2);
            SetControllerRepeatRates((uint8_t)window->savedRepeatRates, (uint8_t)(window->savedRepeatRates >> 8));
        }
    }
    return 0;
}

/* Message command FB 38 entry count targets[count] shows `entry` (a choice) in a child window. It then continues
   with the target listed for the answer given there, which it reads from the child's 4 bits in g_messageGlobalFlags. */
/* 0x8004E318 */
uint32_t AskInChildBoxAndBranch(MessageWindow *window)
{
    uint8_t entry;
    if (!(window->flags & MSGWIN_BUSY)) {
        window->flags |= MSGWIN_BUSY;
        entry = window->script[2];
        if (window->textTable)
            window->childWindow = OpenMessageBox(MESSAGE_BOX_ANY_FREE, window->textTable, entry);
    } else if (!GetMessageBoxStatus(window->childWindow)) {
        uint8_t count, choice;
        int shift;
        shift = window->childWindow * 4;
        choice = (g_messageGlobalFlags & (0xFu << shift)) >> shift;
        window->flags &= ~MSGWIN_BUSY;
        window->script += 3;
        count = *window->script++;
        entry = window->script[choice];
        if (entry != 0xFF && window->textTable) {
            window->flags &= ~MSGWIN_ANIMATED;
            SwitchToMessage(window, entry);
        } else
            window->script += count;
    }
    return MSG_STEP_WAIT;
}
