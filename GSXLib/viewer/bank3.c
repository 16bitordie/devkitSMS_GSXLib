/* placeholder for the init-only data region: the editor patches the
   descriptor + palette + tiles + scrolltable over this whole bank
   (ROM file offset 0xC000, max 16384 bytes).

   While the descriptor magic is missing (as in this placeholder), the
   viewer shows a "NO DATA - PATCH THIS ROM" screen. */

const unsigned char viewer_data_placeholder[16384] = { 0 };
