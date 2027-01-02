import struct, os

def checksum(data):
    return (-sum(data)) & 0xFF

# Build a structure: header (type, length, handle) + formatted fields + strings + double NUL
def make_struct(stype, handle, formatted, strings):
    # formatted: bytes of formatted area INCLUDING type/length/handle? We'll pass full formatted area starting with type.
    # Actually we build: type(1)+length(1)+handle(2)+rest, then strings.
    body = bytearray(formatted)
    # strings
    for s in strings:
        body += s.encode('ascii') + b'\x00'
    # ensure double-NUL terminator
    if not strings:
        body += b'\x00\x00'
    else:
        body += b'\x00'
    # fix length field (index 1) = len(formatted)
    body[1] = len(formatted)
    return bytes(body)

def build_table_2x():
    parts = []
    # Type 0 BIOS
    fmt = bytearray(18)
    fmt[0]=0; fmt[1]=18; # length placeholder
    # handle
    fmt[2]=1; fmt[3]=0
    fmt[4]=1  # vendor str idx
    fmt[5]=2  # version str idx
    fmt[6]=0; fmt[7]=0xF0  # starting segment
    fmt[8]=3  # release date str idx
    fmt[9]=0x0F  # rom size: (0x0F+1)*64K = 1MB
    # characteristics 8 bytes at 10
    for i in range(8): fmt[10+i]=0
    fmt[10]=0x08  # PCI supported? arbitrary
    parts.append(make_struct(0, 1, bytes(fmt), ["ExampleBIOS", "1.0", "01/01/2027"]))
    # Type 1 System
    fmt = bytearray(25)
    fmt[0]=1; fmt[1]=25
    fmt[2]=2; fmt[3]=0
    fmt[4]=1  # manufacturer
    fmt[5]=2  # product
    fmt[6]=3  # version
    fmt[7]=0  # serial (redacted)
    # uuid 16 bytes at 8
    uuid = bytes([0x12,0x34,0x56,0x78,0x9a,0xbc,0xde,0xf0,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88])
    for i in range(16): fmt[8+i]=uuid[i]
    fmt[24]=0x06  # wake-up type
    parts.append(make_struct(1, 2, bytes(fmt), ["Example Computer", "Development Workstation", "1.0"]))
    # Type 2 Baseboard
    fmt = bytearray(13)
    fmt[0]=2; fmt[1]=13
    fmt[2]=3; fmt[3]=0
    fmt[4]=1; fmt[5]=2; fmt[6]=3; fmt[7]=0; fmt[8]=0
    fmt[9]=0x03  # feature flags
    fmt[10]=0; fmt[11]=0  # chassis handle
    fmt[12]=0x0A  # board type
    parts.append(make_struct(2, 3, bytes(fmt), ["Example Board Co", "DevBoard X", "1.0"]))
    # Type 3 Enclosure
    fmt = bytearray(21)
    fmt[0]=3; fmt[1]=21
    fmt[2]=4; fmt[3]=0
    fmt[4]=1  # manufacturer
    fmt[5]=0x03  # desktop
    fmt[6]=2  # version
    fmt[7]=0  # serial
    fmt[8]=0  # asset
    fmt[9]=3  # boot up state
    fmt[10]=3; fmt[11]=3; fmt[12]=3
    # oem defined 4 bytes at 13
    for i in range(4): fmt[13+i]=0
    fmt[17]=0  # height
    fmt[18]=1  # power cords
    fmt[19]=0; fmt[20]=0
    parts.append(make_struct(3, 4, bytes(fmt), ["Example Chassis", "1.0"]))
    # Type 4 Processor
    fmt = bytearray(43)
    fmt[0]=4; fmt[1]=43
    fmt[2]=5; fmt[3]=0
    fmt[4]=1  # socket designation str idx
    fmt[5]=1  # processor type (central)
    fmt[6]=0x01  # family (other? use 0xCD? let's just 0x01)
    # manufacturer str idx 7 -> index 2? we'll set string
    fmt[7]=2
    # processor id 8 bytes at 8
    for i in range(8): fmt[8+i]=0
    fmt[16]=3  # version str idx
    fmt[17]=0x80+0x10  # voltage (legacy format) 1.0? just 0
    fmt[17]=0
    # external clock at 18
    fmt[18]=0x64; fmt[19]=0  # 100 MHz
    # max speed at 20
    fmt[20]=0xE0; fmt[21]=0x0C  # 3296? let's set 3000 = 0x0BB8
    fmt[20]=0xB8; fmt[21]=0x0B
    # current speed at 22
    fmt[22]=0xB8; fmt[23]=0x0B
    fmt[24]=0x41  # status: enabled, populated
    fmt[25]=0x01  # upgrade: other? 
    # cache handles 26-31
    fmt[26]=0xFF; fmt[27]=0xFF
    fmt[28]=0xFF; fmt[29]=0xFF
    fmt[30]=0xFF; fmt[31]=0xFF
    # serial/asset/part str idx 32-34
    fmt[32]=0; fmt[33]=0; fmt[34]=0
    # core count 35
    fmt[35]=8
    # enabled core count 36
    fmt[36]=8
    # thread count 37
    fmt[37]=16
    # characteristics 38-39
    fmt[38]=0; fmt[39]=0
    # processor family2 40-41
    fmt[40]=0; fmt[41]=0
    # core count ext 42-43 (but our fmt is 43 bytes 0..42; need 44). extend
    parts.append(None)  # placeholder
    # rebuild with 48 length for ext
    fmt = bytearray(48)
    fmt[0]=4; fmt[1]=48
    fmt[2]=5; fmt[3]=0
    fmt[4]=1
    fmt[5]=1
    fmt[6]=0x01
    fmt[7]=2
    for i in range(8): fmt[8+i]=0
    fmt[16]=3
    fmt[17]=0
    fmt[18]=0x64; fmt[19]=0
    fmt[20]=0xB8; fmt[21]=0x0B
    fmt[22]=0xB8; fmt[23]=0x0B
    fmt[24]=0x41
    fmt[25]=0x01
    for i in range(6): fmt[26+i]=0xFF
    fmt[32]=0; fmt[33]=0; fmt[34]=0
    fmt[35]=8
    fmt[36]=8
    fmt[37]=16
    fmt[38]=0; fmt[39]=0
    fmt[40]=0; fmt[41]=0
    fmt[42]=0; fmt[43]=0  # core count ext (not needed)
    fmt[44]=0; fmt[45]=0
    fmt[46]=0; fmt[47]=0
    parts[-1] = make_struct(4, 5, bytes(fmt), ["CPU0", "Example CPU Co", "Example CPU Model"])
    # Type 7 Cache
    fmt = bytearray(19)
    fmt[0]=7; fmt[1]=19
    fmt[2]=6; fmt[3]=0
    fmt[4]=1  # socket designation str idx
    # configuration at 5 (2 bytes): enabled, L1
    fmt[5]=0x01; fmt[6]=0x00
    # max cache size at 7: 32KB -> 32 (KB units, bit15=0)
    fmt[7]=32; fmt[8]=0
    # installed size at 9
    fmt[9]=32; fmt[10]=0
    fmt[11]=0; fmt[12]=0  # supported sram
    fmt[13]=0; fmt[14]=0  # current sram
    fmt[15]=0  # speed
    fmt[16]=0  # error correction
    fmt[17]=0x03  # system cache type: instruction? 
    fmt[18]=0x05  # associativity
    parts.append(make_struct(7, 6, bytes(fmt), ["L1-Cache"]))
    # Type 16 Physical Memory Array
    fmt = bytearray(15)
    fmt[0]=16; fmt[1]=15
    fmt[2]=7; fmt[3]=0
    fmt[4]=0x03  # location: system board
    fmt[5]=0x03  # use: system memory
    fmt[6]=0x03  # ecc: none
    # max capacity at 7: 4*1024*1024 KB? let's set 32GB = 33554432 KB -> exceeds uint32? use 0x80000000 marker + extended. Simpler: maxkb = 32*1024*1024 = 33554432 fits uint32. 
    cap_kb = 32*1024*1024
    fmt[7]=cap_kb & 0xFF
    fmt[8]=(cap_kb>>8)&0xFF
    fmt[9]=(cap_kb>>16)&0xFF
    fmt[10]=(cap_kb>>24)&0xFF
    fmt[11]=0; fmt[12]=0  # error info handle
    fmt[13]=2; fmt[14]=0  # number of memory devices
    parts.append(make_struct(16, 7, bytes(fmt), []))
    # Type 17 Memory Device x2 (16GB each)
    for md_handle in (8,9):
        fmt = bytearray(35)
        fmt[0]=17; fmt[1]=35
        fmt[2]=md_handle; fmt[3]=0
        # phys array handle at 4
        fmt[4]=7; fmt[5]=0
        fmt[6]=0; fmt[7]=0  # error info
        fmt[8]=0x40; fmt[9]=0  # total width 64
        fmt[10]=0x40; fmt[11]=0 # data width 64
        # size at 12: 16384 MB? 16GB = 16384 MB, bit15=0
        size_mb = 16384
        fmt[12]=size_mb & 0xFF
        fmt[13]=(size_mb>>8)&0xFF
        fmt[14]=0x00; fmt[15]=0x00  # form/device set? wait offsets
        # Let me set carefully:
        # offset 12-13: size (uint16) MB
        # 14: form factor
        # 15: device set
        # 16: device locator str idx
        # 17: bank locator str idx
        # 18: memory type
        # 19-20: type detail
        # 21-22: speed
        # 23: manufacturer str idx
        # 24: serial str idx
        # 25: asset tag str idx
        # 26: part number str idx
        # 27: attributes
        # 28-31: extended size
        # 32-33: configured speed
        # 34? 
        fmt = bytearray(35)
        fmt[0]=17; fmt[1]=35
        fmt[2]=md_handle; fmt[3]=0
        fmt[4]=7; fmt[5]=0
        fmt[6]=0; fmt[7]=0
        fmt[8]=64; fmt[9]=0
        fmt[10]=64; fmt[11]=0
        fmt[12]=size_mb & 0xFF
        fmt[13]=(size_mb>>8)&0xFF
        fmt[14]=0x09  # DIMM
        fmt[15]=0
        fmt[16]=1  # device locator str
        fmt[17]=2  # bank locator str
        fmt[18]=0x1A  # DDR4
        fmt[19]=0x00; fmt[20]=0x00
        fmt[21]=0x5A; fmt[22]=0x0B  # 2906? just 2400 = 0x0960
        fmt[21]=0x60; fmt[22]=0x09
        fmt[23]=3  # manufacturer str idx
        fmt[24]=0  # serial
        fmt[25]=0  # asset
        fmt[26]=4  # part number str idx
        fmt[27]=0  # attributes
        # extended size 0
        for i in range(4): fmt[28+i]=0
        fmt[32]=0x60; fmt[33]=0x09  # configured speed
        fmt[34]=0
        parts.append(make_struct(17, md_handle, bytes(fmt), ["DIMM_A", "BANK 0", "ExampleMemCo", "PART-123"]))
    # Type 127 End of table
    fmt = bytearray(4)
    fmt[0]=127; fmt[1]=4
    fmt[2]=0xFE; fmt[3]=0xFF
    parts.append(make_struct(127, 0xFEFF, bytes(fmt), []))

    table = b''.join(parts)
    return table

def build_entry_2x(table):
    # 31 bytes
    ep = bytearray(31)
    ep[0:4]=b'_SM_'
    ep[5]=31
    ep[6]=2  # major
    ep[7]=7  # minor
    ep[8]=0; ep[9]=0  # max structure size (placeholder)
    ep[10]=0  # entry revision
    for i in range(5): ep[11+i]=0
    ep[16:21]=b'_DMI_'
    # table length
    tl = len(table)
    ep[22]=tl & 0xFF
    ep[23]=(tl>>8)&0xFF
    # table address (dummy)
    ep[24:28]=struct.pack('<I', 0x00100000)
    # structure count: count non? we'll set 11
    ep[28:30]=struct.pack('<H', 11)
    ep[30]=0x32  # bcd revision? 2.7
    # checksums
    ep[21]=0  # intermediate checksum placeholder
    # intermediate checksum over bytes 16..30
    isum = sum(ep[16:31])
    ep[21] = (-isum) & 0xFF
    # total checksum
    total = sum(ep[0:31])
    ep[4] = (-total) & 0xFF
    return bytes(ep)

def build_entry_3x(table):
    ep = bytearray(24)
    ep[0:5]=b'_SM3_'
    ep[6]=24
    ep[7]=3  # major
    ep[8]=1  # minor
    ep[9]=0  # docrev
    ep[10]=1  # entry revision
    ep[11]=0
    # table max size
    tl = len(table)
    struct.pack_into('<I', ep, 12, tl)
    # table address
    struct.pack_into('<Q', ep, 16, 0x00100000)
    # checksum
    total = sum(ep)
    ep[5] = (-total) & 0xFF
    return bytes(ep)

def main():
    outdir = os.path.dirname(os.path.abspath(__file__))
    table = build_table_2x()
    ep2 = build_entry_2x(table)
    with open(os.path.join(outdir, 'smbios_2x.bin'), 'wb') as f:
        f.write(ep2 + table)
    # Also write separate entry and table
    with open(os.path.join(outdir, 'smbios_2x_entry.bin'), 'wb') as f:
        f.write(ep2)
    with open(os.path.join(outdir, 'smbios_2x_table.bin'), 'wb') as f:
        f.write(table)

    table3 = build_table_2x()  # reuse same table
    ep3 = build_entry_3x(table3)
    with open(os.path.join(outdir, 'smbios_3x.bin'), 'wb') as f:
        f.write(ep3 + table3)
    with open(os.path.join(outdir, 'smbios_3x_entry.bin'), 'wb') as f:
        f.write(ep3)
    with open(os.path.join(outdir, 'smbios_3x_table.bin'), 'wb') as f:
        f.write(table3)
    print("done")

if __name__ == '__main__':
    main()
