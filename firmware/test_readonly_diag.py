#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Source checks of the Stage 1 read-only build (build-vN.sh --readonly-diag, PS5_READONLY_DIAG).

The decisions are host-tested in test_ps5_readonly_policy.c. These checks pin the wiring: the read-only run is the first
statement of the boot entry, the run and its glue contain no writer of the release, the only file write goes to a
volume behind USB, the build refuses the flags that write, and the guard reports success for a refused write (a failed
SetVariable would trip the boot manager's ASSERT in a DEBUG build and stop the console before the log is written).
"""
import re
import unittest
from pathlib import Path

HERE = Path(__file__).parent


def read(name):
    return (HERE / name).read_text()


def norm(text):
    return re.sub(r'\s+', ' ', text)


RUN = read('ps5-readonly-run.h')
GLUE = read('ps5-readonly-diag.h')
POLICY = read('ps5-readonly-policy.h')
BOOT = read('Ps5BootWindows.c')
BUILD = read('build-uefi.py')
SCRIPT = read('build-vN.sh')
MANAGER = read('ps5_boot_manager.py')


class ReadonlyBuildWiring(unittest.TestCase):

    def test_run_is_the_first_statement_of_the_entry(self):
        body = BOOT[BOOT.index('EFI_STATUS Ps5BootPinnedWindows (VOID)\n{\n'):]
        self.assertIn('#ifdef PS5_READONLY_DIAG\n  Ps5RoRun();', body)
        first = body.index('Ps5RoRun();')
        for later in ('Ps5WarmReadRecord();', 'EfiCreateEventReadyToBootEx', 'InstallMultipleProtocolInterfaces',
                       'Ps5RecordLastBoot', 'EfiBootManagerConnectAll'):
            self.assertLess(first, body.index(later) if later in body else len(body), later)

    def test_headers_are_included_only_in_the_readonly_build(self):
        self.assertIn('#ifdef PS5_READONLY_DIAG\n/* Stage 1 read-only diagnostic', BOOT)
        self.assertIn('#include "ps5-readonly-diag.h"\n#include "ps5-readonly-run.h"', BOOT)
        self.assertIn('#if defined(PS5_M2_OVERLAY_N4) || defined(PS5_READONLY_DIAG)', BOOT)

    def test_run_and_glue_contain_no_release_writer(self):
        forbidden = ('Ps5DiagSaveLog', 'Ps5DiagWriteInDir', 'Ps5PowerPresetSave', 'Ps5BcdTestsign', 'Ps5ApplyFanTarget',
                     'Ps5UpdState', 'Ps5FirmwareSelfUpdate', 'Ps5PresetRoot', 'PS5DIAG', 'Ps5SetDelete',
                     'Ps5RecordLastBoot', 'Ps5WarmReadRecord', 'EfiBootManagerRefreshAllBootOption',
                     'EfiBootManagerAddLoadOptionVariable', 'Ps5LabSanDiskDefault', 'Ps5DiagMark', 'Ps5DiagOnce',
                     'Ps5PublishBootDevs', 'Ps5UsbRecover', 'Ps5DiagRun', 'Ps5PowerPresetLoad')
        for name in forbidden:
            self.assertNotIn(name, RUN, name)
            self.assertNotIn(name, GLUE, name)

    def test_no_direct_setvariable_call_in_the_readonly_build(self):
        # The only SetVariable call is the saved pointer inside the guard; the guard itself replaces gRT->SetVariable.
        for text in (RUN, GLUE):
            self.assertNotIn('gRT->SetVariable(', text)
            self.assertNotIn('->SetVariable (', text)
        self.assertIn('gRT->SetVariable = Ps5RoSetVariable;', GLUE)
        self.assertIn('return mPs5RoSetVariableOrig(VariableName', norm(GLUE))

    def test_refused_variable_write_reports_success(self):
        self.assertIn('return EFI_SUCCESS; } return mPs5RoSetVariableOrig(', norm(GLUE))

    def test_only_reset_is_a_shutdown(self):
        for text in (RUN, GLUE):
            for call in re.findall(r'ResetSystem\s*\(([^;]*)\)', text):
                self.assertIn('EfiResetShutdown', call)
        self.assertIn('gRT->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, NULL);', RUN)

    def test_the_only_file_write_goes_to_the_marked_usb_stick(self):
        body = GLUE[GLUE.index('STATIC EFI_STATUS Ps5RoTryUsbLog(VOID)'):]
        body = body[:body.index('\n}\n')]
        order = ['Ps5RoDenyWrites();', 'OpenVolume', 'Ps5RoLogTargetOk(Usb, Ps5RoHasMarker(Root))',
                 'Ps5RoLift(E, TRUE);', 'Ps5RoWriteLogIn(Root);', 'Root->Close(Root);\n    Ps5RoLift(E, FALSE);']
        positions = [body.index(x) for x in order]
        self.assertEqual(positions, sorted(positions), 'deny, open, marker check, lift, write, close, deny again')
        self.assertIn('#define PS5_RO_MARKER         L"\\\\PSW\\\\pswloader-upl.bin"', GLUE)
        self.assertIn('L"PS5RODIAG.LOG"', GLUE)
        self.assertEqual(GLUE.count('OpenVolume'), 1)
        self.assertIn('return (BOOLEAN)(BehindUsb && HasMarker);', POLICY)

    def test_every_whole_disk_is_denied_usb_included(self):
        body = GLUE[GLUE.index('STATIC VOID Ps5RoDenyWrites(VOID)'):]
        body = body[:body.index('\n}\n')]
        self.assertIn('if (!Ps5RoDenyDisk(Partition) || Bio->WriteBlocks == Ps5RoDenyWriteBlocks) {', body)
        self.assertEqual(body.count('Ps5M2BehindUsb('), 1, 'USB appears only in the log line, never in the decision')
        self.assertIn('return (BOOLEAN)!LogicalPartition;', POLICY)
        self.assertNotIn('Ps5M2InstallDeny', GLUE)

    def test_nvme_filter_has_no_usb_exception(self):
        body = GLUE[GLUE.index('STATIC VOID Ps5RoNvmeFilterInstall(VOID)'):]
        body = body[:body.index('\n}\n')]
        self.assertIn('if (Pt->PassThru == Ps5RoPassThru) {\n      continue;\n    }', body)
        self.assertEqual(body.count('Ps5M2BehindUsb('), 1, 'USB appears only in the log line')

    def test_m2_layout_lines_are_labelled(self):
        for line in ('m2-layout lba0_55aa=', 'm2-layout valid', 'm2-layout entry'):
            self.assertIn(line, RUN)
        self.assertIn("PSWloader's layout for drives in the M.2 slot", RUN)

    def test_nvme_filter_and_deny_are_installed_before_the_first_read(self):
        body = RUN[RUN.index('STATIC VOID Ps5RoRun(VOID)'):]
        first_read = min(body.index(x) for x in ('Ps5RoDiskLine(', 'Ps5RoNestedDisk('))
        self.assertLess(body.index('Ps5RoDenyWrites();'), first_read)
        self.assertLess(body.index('Ps5RoNvmeFilterInstall();'), first_read)

    def test_policy_header_is_pure(self):
        self.assertNotIn('#include', POLICY)

    def test_build_refuses_the_flags_that_write(self):
        for name in ("'native_setup'", "'lvgl_ui'", "'log_export'", "'usb_mass_quiet'", "'hdmi_probe'",
                     "'hdmi_prepare'", "'nvme_preinit'", "'warm_reentry'", "'menu_idle_seconds'"):
            self.assertIn(name, BUILD, name)
        self.assertIn("parser.error('--readonly-diag cannot be combined with: '", BUILD)
        self.assertIn("'#define PS5_READONLY_DIAG 1\\n' if args.readonly_diag else ''", BUILD)
        self.assertIn('setup_menu=args.native_setup,\n                         readonly=args.readonly_diag)', BUILD)

    def test_injection_installs_the_guard_first_and_only_in_the_readonly_build(self):
        self.assertIn("def prepare_windows_boot(root,implementation,setup_menu=False,readonly=False):", MANAGER)
        self.assertIn("'  EFI_BOOT_MANAGER_LOAD_OPTION  BootOption;\\n\\n'+('  Ps5RoInstallVariableGuard ();", MANAGER)
        self.assertIn("if readonly else '')+'  Ps5ExtApicOpenIer ();", MANAGER)
        self.assertIn("VOID Ps5RoInstallVariableGuard (VOID);' if readonly else ''))", MANAGER)
        for name in ('ps5-readonly-policy.h', 'ps5-readonly-diag.h', 'ps5-readonly-run.h'):
            self.assertIn("'%s'" % name, MANAGER)

    def test_build_script_has_its_own_flag_set_and_refuses_extra_flags(self):
        self.assertIn('--readonly-diag) READONLY=1 ;;', SCRIPT)
        self.assertIn('FLAGS=(--readonly-diag --lab-rev r6.2.4)', SCRIPT)
        self.assertIn('[ -z "${EXTRA_FLAGS:-}" ] || die "EXTRA_FLAGS cannot be combined with --readonly-diag"', SCRIPT)


if __name__ == '__main__':
    unittest.main()
