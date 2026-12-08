/* **************************************************
   GSXLib - General Scroll eXtended Library
   General purpose 8 way scrolling engine
   for the SEGA Master System, with selectable
   metatile size: 2x2, 4x4 or 8x8 tiles
   ( based on Psidum's GSLib,
     https://github.com/sverx/GSLib )

   The API is identical to GSLib: pick the metatile
   size by linking the matching precompiled module
   (GSXLib_MT2.rel / GSXLib_MT4.rel / GSXLib_MT8.rel)
   and providing data in the corresponding format
   (see FORMATS.md). No game code changes needed.

   For maps that only scroll left and right, the
   sideways-only modules (GSXLib_MT2_H.rel /
   GSXLib_MT4_H.rel / GSXLib_MT8_H.rel) keep the
   window at y 0 and bring in columns of the screen's
   24 rows only: cheaper, and a map one screen
   (192 px) tall needs no padding
   ************************************************** */

#ifndef GSXLIB_H_
#define GSXLIB_H_

/* initialize the scroll engine for the rendering of a new map:
   pass the address of your scrolltable (which can be either in ROM
   or in RAM, if you plan to modify it) and the address of your
   metatile definition table (the engine only reads them: const arrays
   in ROM go in as they are) */
void GSL_initializeMap (const void *scrolltable, const void *metatiles) __sdcccall(0);

/* position the window (the visible screen) at (x,y) pixel
   coordinates inside the map. To be called after GSL_initializeMap
   and before GSL_refreshVDP. It sets the scroll registers with
   interrupts off, and leaves them on or off as it found them: no
   di/ei needed around it. The sideways-only modules ignore y: the
   window stays at the top of the map */
void GSL_positionWindow (unsigned int x, unsigned int y) __sdcccall(0);

/* redraw the whole screen contents (the VDP nametable).
   Needs to be called once after GSL_positionWindow, or whenever you
   reposition the window manually. It is safe to call this during
   active display: it turns interrupts off for each row's writes and
   back on after, so it always returns with interrupts enabled */
void GSL_refreshVDP (void);

/* request a scroll of (x,y) pixels - both values should be in the
   -8 to +8 range. Call this once per frame *during active display*:
   it updates the engine status and prepares the buffers that
   GSL_VBlank will later write to the VDP. The sideways-only modules
   ignore y */
void GSL_scroll (signed char x, signed char y) __sdcccall(0);

/* write the pending updates (rows/columns/metatiles and the
   hardware scroll registers) to the VDP. *Not* active display safe:
   call this as soon as the vertical blanking period begins. It works
   with the shadow registers, and puts them back as they were (GSXStrips
   dispatches its interrupts through them). A row or column scrolled
   in is written once: on a frame with no GSL_scroll before it, only
   the scroll registers are written */
void GSL_VBlank (void);

/* retrieve the address (inside the scrolltable) of the metatile
   which contains the (x,y) pixel of the map */
unsigned char* GSL_metatileLookup (unsigned int x, unsigned int y) __sdcccall(0);

/* retrieve the nametable entry (the tile) at the (x,y) pixel of the map */
unsigned int GSL_tileLookup (unsigned int x, unsigned int y) __sdcccall(0);

/* update on screen the metatile that was last looked up using
   GSL_metatileLookup. Use this after modifying a scrolltable
   located in RAM (think collected coins/rings, destructible
   environments...). The updates are buffered and will be written
   to the VDP by GSL_VBlank. Max updates per frame: 8 (MT2),
   4 (MT4) or 2 (MT8).
   WARNING: call this *only* if the metatile is currently fully
   visible on screen */
void GSL_metatileUpdate (void);

/* same as GSL_metatileUpdate, but for a metatile at (x,y) pixel
   coordinates and at the specified scrolltable array offset, with
   no previous lookup needed */
void GSL_metatileUpdateCustom (unsigned int x, unsigned int y, unsigned int offset) __sdcccall(0);

/* getters for the current map/window status */
unsigned int GSL_getMapWidthInPixels (void);
unsigned int GSL_getMapHeightInPixels (void);
unsigned int GSL_getMapWidthInMetatiles (void);
unsigned int GSL_getMapHeightInMetatiles (void);
unsigned int GSL_getScrolltableSize (void);
unsigned char* GSL_getScrolltableAddress (void);
unsigned int GSL_getCurrentX (void);
unsigned int GSL_getCurrentY (void);
unsigned char GSL_getCollisionCount (void);

#endif /* GSXLIB_H_ */
