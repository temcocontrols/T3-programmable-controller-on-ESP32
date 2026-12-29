/*
 * Place the 300-word register file (modbus.c symbol test, 600 bytes) so it
 * ends on a page boundary. The following .guard pages stay in the load image
 * only so the test can mark them inaccessible. An index of 300 or higher
 * then faults. SUBALIGN(1) keeps the 600-byte object from being shifted off
 * that boundary by the input section's alignment.
 */
SECTIONS
{
  .regfile ALIGN(4096) : SUBALIGN(1) {
    . += 4096 - 600;
    *(.bss.test)
  }
  .guard ALIGN(4096) (NOLOAD) : {
    regfile_guard_start = .;
    . += 0x100000;
    regfile_guard_end = .;
  }
}
INSERT AFTER .bss;
