# A standard user's process without an account (dot-sourced by normal_user.ps1): this shell's own token made
# restricted, BUILTIN\Administrators deny-only, every privilege but SeChangeNotify dropped, Medium integrity, the user
# its owner; started with CreateProcessAsUser (a restricted copy of the caller's own token needs no
# SeAssignPrimaryToken). What it can write is what the user's own SID and Users are granted, as for a standard account.
# Run from an administrator shell (over ssh: elevated already).
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using Microsoft.Win32.SafeHandles;

public static class RestrictedRun {
  [StructLayout(LayoutKind.Sequential)] struct SidAndAttributes { public IntPtr Sid; public uint Attributes; }
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct StartupInfo {
    public int cb; public string lpReserved, lpDesktop, lpTitle; public int dwX, dwY, dwXSize, dwYSize, dwXCountChars,
    dwYCountChars, dwFillAttribute, dwFlags; public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput,
    hStdOutput, hStdError; }
  [StructLayout(LayoutKind.Sequential)] struct ProcessInformation { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
  [DllImport("advapi32.dll", SetLastError = true)] static extern bool OpenProcessToken(IntPtr p, uint access, out IntPtr t);
  [DllImport("advapi32.dll", SetLastError = true)] static extern bool CreateRestrictedToken(IntPtr t, uint flags, uint nDisable,
    SidAndAttributes[] disable, uint nDelete, IntPtr delete, uint nRestrict, IntPtr restrict, out IntPtr r);
  [DllImport("advapi32.dll", SetLastError = true)] static extern bool SetTokenInformation(IntPtr t, int cls, IntPtr info, int len);
  [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcessAsUser(IntPtr t,
    string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, ref StartupInfo si,
    out ProcessInformation pi);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool SetHandleInformation(IntPtr h, uint mask, uint flags);
  [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();
  [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
  [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr h, out uint code);
  [DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr h, uint code);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  [StructLayout(LayoutKind.Sequential)] struct SecurityAttributes { public int nLength; public IntPtr lpSecurityDescriptor; public bool bInheritHandle; }
  [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool
    ConvertStringSecurityDescriptorToSecurityDescriptor(string sddl, uint rev, out IntPtr sd, IntPtr size);
  [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr CreateWindowStation(string name,
    uint flags, uint access, ref SecurityAttributes sa);
  [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr CreateDesktop(string name,
    IntPtr device, IntPtr mode, uint flags, uint access, ref SecurityAttributes sa);
  [DllImport("advapi32.dll", SetLastError = true)] static extern bool GetSecurityDescriptorDacl(IntPtr sd, out bool present,
    out IntPtr dacl, out bool defaulted);
  [DllImport("user32.dll", SetLastError = true)] static extern IntPtr GetProcessWindowStation();
  [DllImport("user32.dll", SetLastError = true)] static extern bool SetProcessWindowStation(IntPtr w);

  // The ssh session's window station and desktop grant Administrators, which the token has deny-only (its processes
  // die in user32's start, 0xC0000142): one of its own, granting the user, made once.
  static string desktop_;
  static string Desktop(string user) {
    if (desktop_ != null) return desktop_;
    IntPtr sd;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptor("D:(A;;GA;;;" + user + ")(A;;GA;;;SY)S:(ML;;NW;;;ME)", 1, out sd, IntPtr.Zero))
      Fail("ConvertStringSecurityDescriptorToSecurityDescriptor");
    var sa = new SecurityAttributes { nLength = Marshal.SizeOf(typeof(SecurityAttributes)), lpSecurityDescriptor = sd };
    string name = "rekit-standard-user-" + System.Diagnostics.Process.GetCurrentProcess().Id;
    IntPtr ws = CreateWindowStation(name, 0, 0x37F /* WINSTA_ALL_ACCESS */, ref sa);
    if (ws == IntPtr.Zero) Fail("CreateWindowStation");
    IntPtr was = GetProcessWindowStation();
    if (!SetProcessWindowStation(ws)) Fail("SetProcessWindowStation");
    IntPtr d = CreateDesktop("Default", IntPtr.Zero, IntPtr.Zero, 0, 0x10000000 /* GENERIC_ALL */, ref sa);
    SetProcessWindowStation(was);
    if (d == IntPtr.Zero) Fail("CreateDesktop");
    return desktop_ = name + @"\Default";  // both handles kept open while this shell runs
  }

  static IntPtr Sid(string s) {
    var sid = new SecurityIdentifier(s);
    var b = new byte[sid.BinaryLength];
    sid.GetBinaryForm(b, 0);
    IntPtr p = Marshal.AllocHGlobal(b.Length);
    Marshal.Copy(b, 0, p, b.Length);
    return p;
  }
  static void Fail(string what) { throw new Exception(what + " failed (" + Marshal.GetLastWin32Error() + ")"); }

  // Runs `cmd` (a whole command line; `app` its program) restricted, stdout and stderr into the two files; the exit
  // code, or -1 when it ran past `seconds` (then stopped: its own process only). `until`: a file (or ""); 3 seconds
  // after it is there the program is stopped and 0 returned, for one that doesn't end by itself.
  public static int Run(string app, string cmd, string cwd, string outFile, string errFile, int seconds, string until) {
    IntPtr tok, rt;
    if (!OpenProcessToken(GetCurrentProcess(), 0x1 | 0x2 | 0x8 | 0x80 | 0x100, out tok)) Fail("OpenProcessToken");
    IntPtr admins = Sid("S-1-5-32-544"), medium = Sid("S-1-16-8192"), user = Sid(WindowsIdentity.GetCurrent().User.Value);
    var disable = new SidAndAttributes[] { new SidAndAttributes { Sid = admins, Attributes = 0 } };
    if (!CreateRestrictedToken(tok, 0x1 /* DISABLE_MAX_PRIVILEGE */, 1, disable, 0, IntPtr.Zero, 0, IntPtr.Zero, out rt))
      Fail("CreateRestrictedToken");
    int sz = Marshal.SizeOf(typeof(SidAndAttributes));
    IntPtr label = Marshal.AllocHGlobal(sz);
    Marshal.StructureToPtr(new SidAndAttributes { Sid = medium, Attributes = 0x20 /* SE_GROUP_INTEGRITY */ }, label, false);
    if (!SetTokenInformation(rt, 25 /* TokenIntegrityLevel */, label, sz + 12)) Fail("SetTokenInformation(integrity)");
    IntPtr owner = Marshal.AllocHGlobal(IntPtr.Size);
    Marshal.WriteIntPtr(owner, user);
    if (!SetTokenInformation(rt, 4 /* TokenOwner */, owner, IntPtr.Size)) Fail("SetTokenInformation(owner)");
    // The elevated token's default DACL grants Administrators and SYSTEM: the child could not open its own process.
    IntPtr dsd, dacl = IntPtr.Zero;
    bool present, defaulted;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptor("D:(A;;GA;;;" + WindowsIdentity.GetCurrent().User.Value + ")(A;;GA;;;SY)", 1, out dsd, IntPtr.Zero) ||
        !GetSecurityDescriptorDacl(dsd, out present, out dacl, out defaulted))
      Fail("the default DACL");
    IntPtr dd = Marshal.AllocHGlobal(IntPtr.Size);
    Marshal.WriteIntPtr(dd, dacl);
    if (!SetTokenInformation(rt, 6 /* TokenDefaultDacl */, dd, IntPtr.Size)) Fail("SetTokenInformation(default DACL)");
    using (var o = new FileStream(outFile, FileMode.Create, FileAccess.Write, FileShare.Read))
    using (var e = new FileStream(errFile, FileMode.Create, FileAccess.Write, FileShare.Read))
    using (var i = new FileStream(outFile + ".in", FileMode.Create, FileAccess.ReadWrite, FileShare.Read)) {  // an empty stdin
      foreach (SafeFileHandle h in new[] { o.SafeFileHandle, e.SafeFileHandle, i.SafeFileHandle })
        SetHandleInformation(h.DangerousGetHandle(), 1, 1);
      var si = new StartupInfo { cb = Marshal.SizeOf(typeof(StartupInfo)), dwFlags = 0x100, lpDesktop = Desktop(WindowsIdentity.GetCurrent().User.Value), hStdInput = i.SafeFileHandle.DangerousGetHandle(),
                                 hStdOutput = o.SafeFileHandle.DangerousGetHandle(), hStdError = e.SafeFileHandle.DangerousGetHandle() };
      ProcessInformation pi;
      if (!CreateProcessAsUser(rt, app, new StringBuilder(cmd), IntPtr.Zero, IntPtr.Zero, true, 0x08000000 /* CREATE_NO_WINDOW */,
                               IntPtr.Zero, cwd, ref si, out pi))
        Fail("CreateProcessAsUser");
      uint code = 0;
      bool late, there = false;
      var clock = System.Diagnostics.Stopwatch.StartNew();
      while ((late = WaitForSingleObject(pi.hProcess, 250) != 0) && clock.Elapsed.TotalSeconds < seconds)
        if (until != "" && File.Exists(until)) { there = true; late = WaitForSingleObject(pi.hProcess, 3000) != 0; break; }
      if (late) { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 10000); }
      GetExitCodeProcess(pi.hProcess, out code);
      CloseHandle(pi.hThread); CloseHandle(pi.hProcess); CloseHandle(rt); CloseHandle(tok);
      return late ? (there ? 0 : -1) : (int)code;
    }
  }
}
'@

# One restricted run: the exit code; its output in $script:RestrictedOut. `raw`: the command line after the program as
# given (cmd.exe's own quoting), in place of `argv`.
function Start-Restricted([string]$exe, [string[]]$argv, [string]$cwd, [string]$tag, [int]$seconds = 600, [string]$raw = '', [string]$until = '') {
  $q = { param($a) if ($a -match '[\s"]') { '"' + ($a -replace '"', '\"') + '"' } else { $a } }
  $line = if ($raw) { "`"$exe`" $raw" } else { (@($exe) + $argv | ForEach-Object { & $q $_ }) -join ' ' }
  $o = Join-Path $Work "$tag-out.txt"; $e = Join-Path $Work "$tag-err.txt"
  $code = [RestrictedRun]::Run($exe, $line, $cwd, $o, $e, $seconds, $until)
  $script:RestrictedOut = ((Get-Content -LiteralPath $o -Raw -ErrorAction SilentlyContinue) + "`n" + (Get-Content -LiteralPath $e -Raw -ErrorAction SilentlyContinue))
  return $code
}
