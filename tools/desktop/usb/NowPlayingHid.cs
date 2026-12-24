// The song messages over the USB cable: the vendor-defined HID collection of
// the DSi's speaker 5D1D. Windows lets a normal program open such a collection
// (it keeps only keyboards, mice and the like for itself), and no driver is
// needed. Nothing is sent before the collection has shown the right numbers.
#nullable enable
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace DSiMusic
{
    internal sealed unsafe class HidRoads : ISongRoads
    {
        private const string Device = "vid_cafe&pid_5d1d";
        private const ushort Page = 0xff44, Usage = 1, OutSize = 64, InSize = 16;
        private const byte OutNumber = 2, InNumber = 3;

        public ISongRoad? Open(out RoadFault fault)
        {
            fault = RoadFault.None;
            foreach (string path in Paths())
            {
                if (!path.Contains(Device, StringComparison.OrdinalIgnoreCase)) continue;
                // Without any right first: enough to ask what it is.
                using (var look = CreateFile(path, 0, 3, 0, 3, 0, 0))
                    if (look.IsInvalid || !Ours(look)) continue;
                // One handle each: a waiting read must not hold up a write.
                var write = CreateFile(path, GenericWrite, 3, 0, 3, 0, 0);
                int error = Marshal.GetLastPInvokeError();
                if (write.IsInvalid) { write.Dispose(); fault = Fault(error); continue; }
                var read = CreateFile(path, GenericRead, 3, 0, 3, Overlapped, 0);
                error = Marshal.GetLastPInvokeError();
                if (read.IsInvalid) { read.Dispose(); write.Dispose(); fault = Fault(error); continue; }
                fault = RoadFault.None;
                return new Road(write, read);
            }
            return null;
        }

        private static bool Ours(SafeFileHandle handle)
        {
            var id = new Attributes { Size = sizeof(Attributes) };
            if (!HidD_GetAttributes(handle, ref id) || id.Vendor != 0xcafe || id.Product != 0x5d1d) return false;
            if (!HidD_GetPreparsedData(handle, out nint data)) return false;
            try
            {
                ushort* caps = stackalloc ushort[64];
                return HidP_GetCaps(data, caps) == 0x00110000 && caps[0] == Usage && caps[1] == Page && caps[2] == InSize && caps[3] == OutSize;
            }
            finally { HidD_FreePreparsedData(data); }
        }

        private static List<string> Paths()
        {
            var found = new List<string>();
            HidD_GetHidGuid(out var hid);
            // The list may grow between the two calls.
            for (int tries = 0; tries < 4; tries++)
            {
                if (CM_Get_Device_Interface_List_SizeW(out uint size, hid, null, 0) != 0 || size is < 2 or > 1 << 20) return found;
                var text = new char[size];
                int result = CM_Get_Device_Interface_ListW(hid, null, text, size, 0);
                if (result == 26) continue;                      // CR_BUFFER_SMALL
                if (result != 0) return found;
                foreach (string path in new string(text).Split('\0', StringSplitOptions.RemoveEmptyEntries)) found.Add(path);
                return found;
            }
            return found;
        }

        // ACCESS_DENIED, SHARING_VIOLATION and PRIVILEGE_NOT_HELD: no way in.
        // The numbers of a device that went away. Anything else may pass.
        private static RoadFault Fault(int error) => error switch
        {
            5 or 32 or 1314 => RoadFault.Refused,
            2 or 3 or 6 or 21 or 55 or 433 or 995 or 1167 or 1617 => RoadFault.Gone,
            _ => RoadFault.Busy
        };

        private sealed class Road : ISongRoad
        {
            private readonly SafeFileHandle write, read;
            private readonly ManualResetEvent arrived = new(false);
            private readonly byte[] output = GC.AllocateArray<byte>(OutSize, true), input = GC.AllocateArray<byte>(InSize, true);
            private NativeOverlapped* wait;
            private bool asked;

            public Road(SafeFileHandle write, SafeFileHandle read)
            {
                (this.write, this.read) = (write, read);
                wait = (NativeOverlapped*)NativeMemory.AllocZeroed((nuint)sizeof(NativeOverlapped));
            }
            public WaitHandle Arrived => arrived;

            public RoadFault Send(ReadOnlySpan<byte> report)
            {
                output[0] = OutNumber;
                report[..Wire.Report].CopyTo(output.AsSpan(1));
                return HidD_SetOutputReport(write, output, OutSize) ? RoadFault.None : Fault(Marshal.GetLastPInvokeError());
            }

            public bool Receive(Span<byte> reply, out RoadFault fault)
            {
                fault = RoadFault.None;
                // Each round either takes one report that has come or waits for the next.
                for (int round = 0; round < 64; round++)
                {
                    uint got;
                    if (!asked)
                    {
                        arrived.Reset();
                        *wait = default;
                        wait->EventHandle = arrived.SafeWaitHandle.DangerousGetHandle();
                        asked = ReadFile(read, input, InSize, 0, wait) || Marshal.GetLastPInvokeError() == 997;
                        if (!asked) { fault = Lost(Marshal.GetLastPInvokeError()); return false; }
                    }
                    if (!GetOverlappedResult(read, wait, out got, false))
                    {
                        int error = Marshal.GetLastPInvokeError();
                        if (error == 996) return false;          // ERROR_IO_INCOMPLETE
                        asked = false;
                        fault = Lost(error);
                        return false;
                    }
                    asked = false;
                    if (got != InSize || input[0] != InNumber) continue;
                    input.AsSpan(1, Wire.Reply).CopyTo(reply);
                    return true;
                }
                return false;
            }
            // A read that fails has no second try on this handle.
            private static RoadFault Lost(int error) => Fault(error) == RoadFault.Refused ? RoadFault.Refused : RoadFault.Gone;

            public void Dispose()
            {
                if (wait == null) return;
                bool over = true;
                if (asked)
                {
                    // Windows writes into the buffer until the read has ended.
                    CancelIoEx(read, wait);
                    over = GetOverlappedResult(read, wait, out _, false) || Marshal.GetLastPInvokeError() != 996 || arrived.WaitOne(500);
                }
                read.Dispose();
                write.Dispose();
                // Better a few bytes lost than written to after they were given back.
                if (!over) { stuck.Add(this); return; }
                NativeMemory.Free(wait);
                wait = null;
                arrived.Dispose();
            }
            private static readonly List<Road> stuck = [];
        }

        private const uint GenericRead = 0x80000000, GenericWrite = 0x40000000, Overlapped = 0x40000000;
        [StructLayout(LayoutKind.Sequential)]
        private struct Attributes { public int Size; public ushort Vendor, Product, Version; }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true, EntryPoint = "CreateFileW")]
        private static extern SafeFileHandle CreateFile(string name, uint access, uint share, nint security, uint disposition, uint flags, nint template);
        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool ReadFile(SafeFileHandle file, byte[] buffer, uint size, nint read, NativeOverlapped* overlapped);
        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool GetOverlappedResult(SafeFileHandle file, NativeOverlapped* overlapped, out uint bytes, [MarshalAs(UnmanagedType.Bool)] bool wait);
        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool CancelIoEx(SafeFileHandle file, NativeOverlapped* overlapped);
        [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern int CM_Get_Device_Interface_List_SizeW(out uint size, in Guid type, string? device, uint flags);
        [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern int CM_Get_Device_Interface_ListW(in Guid type, string? device, [Out] char[] list, uint size, uint flags);
        [DllImport("hid.dll")]
        private static extern void HidD_GetHidGuid(out Guid guid);
        [DllImport("hid.dll")]
        [return: MarshalAs(UnmanagedType.U1)]
        private static extern bool HidD_GetAttributes(SafeFileHandle device, ref Attributes attributes);
        [DllImport("hid.dll")]
        [return: MarshalAs(UnmanagedType.U1)]
        private static extern bool HidD_GetPreparsedData(SafeFileHandle device, out nint data);
        [DllImport("hid.dll")]
        [return: MarshalAs(UnmanagedType.U1)]
        private static extern bool HidD_FreePreparsedData(nint data);
        [DllImport("hid.dll")]
        private static extern int HidP_GetCaps(nint data, ushort* caps);
        [DllImport("hid.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.U1)]
        private static extern bool HidD_SetOutputReport(SafeFileHandle device, byte[] report, uint size);
    }

    // Waits of a few milliseconds. The usual ones of Windows end with its clock
    // tick, 15.6 ms apart, which would make a cover take four times as long.
    internal sealed class ShortWait : IDisposable
    {
        private sealed class Timer : WaitHandle { public Timer(nint handle) => SafeWaitHandle = new(handle, true); }
        private readonly Timer? timer;
        private readonly WaitHandle[] three = new WaitHandle[3], two = new WaitHandle[2];

        public ShortWait()
        {
            nint handle = CreateWaitableTimerExW(0, 0, 2, 0x1f0003);        // high resolution, since Windows 10 1803
            if (handle == 0) handle = CreateWaitableTimerExW(0, 0, 0, 0x1f0003);
            if (handle != 0) timer = new(handle);
        }
        /// <summary>Until the time is over or one of the two is set.</summary>
        public void Wait(int ms, WaitHandle first, WaitHandle second)
        {
            if (ms <= 0) return;
            if (timer != null && ms < 32)
            {
                long due = -10000L * ms;
                if (SetWaitableTimer(timer.SafeWaitHandle, due, 0, 0, 0, false))
                {
                    (three[0], three[1], three[2]) = (first, second, timer);
                    WaitHandle.WaitAny(three, ms + 50);
                    return;
                }
            }
            (two[0], two[1]) = (first, second);
            WaitHandle.WaitAny(two, ms);
        }
        public void Dispose() => timer?.Dispose();

        [DllImport("kernel32.dll", SetLastError = true, ExactSpelling = true)]
        private static extern nint CreateWaitableTimerExW(nint security, nint name, uint flags, uint access);
        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool SetWaitableTimer(SafeWaitHandle timer, in long due, int period, nint routine, nint state, [MarshalAs(UnmanagedType.Bool)] bool resume);
    }
}
