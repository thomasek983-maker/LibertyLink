#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
import struct
import unittest
from inspect_input_imports import scan, InvalidPE

# Synthetic x86 image only; no actual executable, user file or game content.
def fixture(delay_va=False):
    b=bytearray(0x1400)
    def pack(fmt,off,*values):struct.pack_into(fmt,b,off,*values)
    def put(rva, data):b[rva-0x1000+0x400:rva-0x1000+0x400+len(data)]=data
    def ru32(rva,*values):put(rva,struct.pack('<'+'I'*len(values),*values))
    b[:2]=b'MZ';pack('<I',0x3c,0x80);b[0x80:0x84]=b'PE\0\0'
    pack('<HHIIIHH',0x84,0x14c,1,0,0,0,224,0)
    opt=0x98;pack('<H',opt,0x10b);pack('<I',opt+28,0x400000);pack('<I',opt+60,0x400);pack('<I',opt+92,16)
    pack('<II',opt+96+8,0x1100,60);pack('<II',opt+96+8*13,0x1200,64)
    section=opt+224;b[section:section+8]=b'.idata\0\0';pack('<IIII',section+8,0x1000,0x1000,0x1000,0x400)
    ru32(0x1100,0x1300,0,0,0x1400,0x1340);ru32(0x1114,0x1320,0,0,0x1410,0x1350)
    ru32(0x1300,0x1500,0x1520,0x80000007,0);ru32(0x1320,0x1540,0)
    put(0x1400,b'USER32.dll\0');put(0x1410,b'private-example.dll\0')
    put(0x1500,b'\0\0GetRawInputData\0');put(0x1520,b'\0\0GetCursorPos\0');put(0x1540,b'\0\0DoNotReportThisString\0')
    base=0x400000 if delay_va else 0
    ru32(0x1200,0 if delay_va else 1,base+0x1430,0,base+0x1370,base+0x1360,0,0,0)
    put(0x1430,b'DINPUT8.dll\0');ru32(0x1360,base+0x1560,0);put(0x1560,b'\0\0DirectInput8Create\0')
    return b

class ImportTests(unittest.TestCase):
    def test_direct_and_delay(self):
        for va in (False,True):
            report=scan(bytes(fixture(va)))
            self.assertEqual(report['static_import_modules'],['user32.dll'])
            self.assertEqual(report['static_input_api_imports'],['user32.dll!getcursorpos','user32.dll!getrawinputdata'])
            self.assertEqual(report['delay_import_modules'],['dinput8.dll'])
            self.assertEqual(report['delay_input_api_imports'],['dinput8.dll!directinput8create'])
            self.assertFalse(report['actual_gameplay_input_verified'])
            self.assertFalse(report['exclusive_capture_verified'])
            self.assertNotIn('private-example',str(report));self.assertNotIn('DoNotReport',str(report))
    def test_ordinal_only_does_not_invent_api(self):
        b=fixture();struct.pack_into('<II',b,0x400+0x360,0x80000001,0)
        self.assertEqual(scan(bytes(b))['delay_import_modules'],['dinput8.dll'])
        self.assertEqual(scan(bytes(b))['delay_input_api_imports'],[])
    def test_missing_directories_is_inconclusive(self):
        b=fixture();struct.pack_into('<II',b,0x98+96+8,0,0);struct.pack_into('<II',b,0x98+96+8*13,0,0)
        r=scan(bytes(b));self.assertEqual(r['static_input_api_imports'],[]);self.assertFalse(r['exclusive_capture_verified'])
    def test_invalid_fails_closed(self):
        for mutation in [
            lambda b:struct.pack_into('<I',b,0x3c,0xffffffff),
            lambda b:struct.pack_into('<H',b,0x84,0x8664),
            lambda b:struct.pack_into('<I',b,0x98+92,17),
            lambda b:struct.pack_into('<I',b,0x98+96+8,0x99999999),
            lambda b:struct.pack_into('<I',b,0x98+96+8+4,20),
            lambda b:struct.pack_into('<I',b,0x400+0x100,0x99999999),
            lambda b:struct.pack_into('<I',b,0x400+0x200,8),
            lambda b:struct.pack_into('<I',b,0x400+0x300,0x7fffffff),
        ]:
            b=fixture();mutation(b)
            with self.assertRaises(InvalidPE):scan(bytes(b))
        for bad in (b'',b'MZ'+b'\0'*100,bytes(fixture())[:1024]):
            with self.assertRaises(InvalidPE):scan(bad)

if __name__=='__main__':unittest.main()
