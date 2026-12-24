// Windows Core Audio (WASAPI) COM interop and endpoint enumeration for the
// DSi Music USB-C audio monitor tool.
// Target: .NET Framework 4.8 x64, csc /langversion:5, System.dll + System.Core.dll only.
// This file only declares interfaces and enumerates endpoints; it never opens a
// default device on its own and never changes any device setting.

using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace DSiMusic
{
    internal class Endpoint
    {
        public string Id;          // IMMDevice endpoint id, passed back to WindowsAudio.Open
        public string Name;        // PKEY_Device_FriendlyName, e.g. "Speakers (DSi Music USB Audio Lab)"
        public string Product;     // PKEY_DeviceInterface_FriendlyName, e.g. "DSi Music USB Audio Lab"
        public string HardwareId;  // parent PnP id when available, e.g. "USB\VID_CAFE&PID_5D1A&MI_01\..."
        public bool Capture;

        public override string ToString()
        {
            return Name ?? Id ?? string.Empty;
        }
    }

    // These flags are hints for the waiting screen, never permissions to
    // open an audio endpoint. A BOOTSEL device may be an unrelated RP2040.
    [Flags]
    internal enum UsbPresence { None = 0, Boot = 1, Source = 2, Speaker = 4 }

    internal static class WindowsAudio
    {
        [DllImport("cfgmgr32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
        static extern uint CM_Get_Device_ID_List_SizeW(out uint size, string filter, uint flags);

        [DllImport("cfgmgr32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
        static extern uint CM_Get_Device_ID_ListW(string filter, [Out] char[] buffer, uint size, uint flags);

        internal static UsbPresence AttachedUsb()
        {
            // Present devices on the USB enumerator only. No drive probing or
            // PnP operations. Discard the instance paths after classification.
            const uint presentUsb = 0x100 | 1;
            const uint smallBuffer = 0x1a;
            for (int tries = 0; tries < 2; ++tries)
            {
                uint n;
                if (CM_Get_Device_ID_List_SizeW(out n, "USB", presentUsb) != 0 ||
                    n < 2 || n > 1024 * 1024) break;
                var ids = new char[n];
                uint rc = CM_Get_Device_ID_ListW("USB", ids, n, presentUsb);
                if (rc == smallBuffer) continue;
                if (rc != 0) break;
                UsbPresence result = UsbPresence.None;
                for (int i = 0; i < ids.Length && ids[i] != 0; )
                {
                    int end = Array.IndexOf(ids, '\0', i);
                    if (end < 0) break;
                    result |= Identify(new string(ids, i, end - i));
                    i = end + 1;
                }
                return result;
            }
            return UsbPresence.None;
        }

        internal static UsbPresence Identify(string id)
        {
            if (id.Length < 22 || !id.StartsWith(@"USB\VID_", StringComparison.OrdinalIgnoreCase) ||
                (id[21] != '\\' && id[21] != '&')) return UsbPresence.None;
            switch (id.Substring(8, 13).ToUpperInvariant())
            {
                case "2E8A&PID_0003": return UsbPresence.Boot;
                case "CAFE&PID_5D1A": return UsbPresence.Source;
                case "CAFE&PID_5D1B":
                case "CAFE&PID_5D1C": return UsbPresence.Speaker;   // with the remote control
                case "CAFE&PID_5D1D": return UsbPresence.Speaker;   // and with the song of the PC
                default: return UsbPresence.None;
            }
        }

        const int eRender = 0;
        const int eCapture = 1;
        const int DEVICE_STATE_ACTIVE = 0x00000001;
        const int STGM_READ = 0;
        const int CLSCTX_ALL = 0x17;
        const ushort VT_LPWSTR = 31;

        static readonly Guid CLSID_MMDeviceEnumerator = new Guid("BCDE0395-E52F-467C-8E3D-C4579291692E");
        static readonly Guid IID_IAudioClient = new Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2");
        static readonly Guid IID_IDeviceTopology = new Guid("2A07407E-6497-4A18-9787-32F79BD0D98F");

        // Endpoint display name ("Speakers (X)").
        static readonly PropertyKey PKEY_Device_FriendlyName =
            new PropertyKey(new Guid("a45c254e-df1c-4efd-8020-67d146a850e0"), 14);
        // Adapter/product name ("X"), from the device interface.
        static readonly PropertyKey PKEY_DeviceInterface_FriendlyName =
            new PropertyKey(new Guid("026e516e-b814-414b-83cd-856d6fef4822"), 2);
        // Endpoint property that holds "{1}.<parent PnP instance id>", e.g. "{1}.USB\VID_CAFE&PID_5D1A&MI_01\...".
        static readonly PropertyKey PKEY_Endpoint_ParentDeviceId =
            new PropertyKey(new Guid("b3f8fa53-0004-438e-9003-51a46e139bfc"), 2);
        // Endpoint's own instance id (SWD\MMDEVAPI\...), last-resort fallback.
        static readonly PropertyKey PKEY_Device_InstanceId =
            new PropertyKey(new Guid("78c34fc8-104a-4aca-9ea4-524d52996e57"), 256);

        // Lists active endpoints of one direction. Never inserts or marks a default device.
        public static List<Endpoint> List(bool capture)
        {
            List<Endpoint> result = new List<Endpoint>();
            IMMDeviceEnumerator enumerator = CreateEnumerator();
            IMMDeviceCollection collection = null;
            try
            {
                Check(enumerator.EnumAudioEndpoints(capture ? eCapture : eRender, DEVICE_STATE_ACTIVE, out collection),
                    "IMMDeviceEnumerator.EnumAudioEndpoints");
                uint count;
                Check(collection.GetCount(out count), "IMMDeviceCollection.GetCount");
                for (uint i = 0; i < count; i++)
                {
                    IMMDevice device = null;
                    try
                    {
                        if (collection.Item(i, out device) != 0 || device == null)
                            continue;
                        Endpoint e = Describe(device, capture);
                        if (e != null)
                            result.Add(e);
                    }
                    finally
                    {
                        Release(device);
                    }
                }
            }
            finally
            {
                Release(collection);
                Release(enumerator);
            }
            return result;
        }

        // The output Windows uses now, or null. Only a first suggestion for the
        // user: nothing is ever moved to it on its own.
        public static string DefaultOutput()
        {
            IMMDeviceEnumerator enumerator = CreateEnumerator();
            IMMDevice device = null;
            try
            {
                string id;
                return enumerator.GetDefaultAudioEndpoint(eRender, 1, out device) == 0 && device != null &&
                       device.GetId(out id) == 0 ? id : null;
            }
            finally
            {
                Release(device);
                Release(enumerator);
            }
        }

        // Activates IAudioClient on exactly the endpoint named by id. No default-device fallback.
        public static IAudioClient Open(string id)
        {
            if (string.IsNullOrEmpty(id))
                throw new ArgumentException("An explicit endpoint id is required.", "id");
            IMMDeviceEnumerator enumerator = CreateEnumerator();
            IMMDevice device = null;
            try
            {
                Check(enumerator.GetDevice(id, out device), "IMMDeviceEnumerator.GetDevice");
                Guid iid = IID_IAudioClient;
                object client;
                Check(device.Activate(ref iid, CLSCTX_ALL, IntPtr.Zero, out client), "IMMDevice.Activate(IAudioClient)");
                return (IAudioClient)client;
            }
            finally
            {
                Release(device);
                Release(enumerator);
            }
        }

        static Endpoint Describe(IMMDevice device, bool capture)
        {
            string id;
            if (device.GetId(out id) != 0 || string.IsNullOrEmpty(id))
                return null;
            Endpoint e = new Endpoint();
            e.Id = id;
            e.Capture = capture;

            IPropertyStore store = null;
            bool store_ok = false;
            try
            {
                if (device.OpenPropertyStore(STGM_READ, out store) == 0 && store != null)
                {
                    e.Name = ReadString(store, PKEY_Device_FriendlyName);
                    e.Product = ReadString(store, PKEY_DeviceInterface_FriendlyName);
                    e.HardwareId = StripEnumeratorPrefix(ReadString(store, PKEY_Endpoint_ParentDeviceId));
                    if (string.IsNullOrEmpty(e.HardwareId))
                        e.HardwareId = TopologyParentId(device);
                    if (string.IsNullOrEmpty(e.HardwareId))
                        e.HardwareId = ReadString(store, PKEY_Device_InstanceId);
                    store_ok = true;
                }
            }
            finally
            {
                Release(store);
            }
            if (!store_ok)
                e.HardwareId = TopologyParentId(device);
            if (string.IsNullOrEmpty(e.Name))
                e.Name = e.Product ?? id;
            return e;
        }

        // "{1}.USB\VID_..." -> "USB\VID_..."
        static string StripEnumeratorPrefix(string value)
        {
            if (string.IsNullOrEmpty(value))
                return value;
            if (value.Length > 0 && value[0] == '{')
            {
                int close = value.IndexOf("}.", StringComparison.Ordinal);
                if (close > 0)
                    return value.Substring(close + 2);
            }
            return value;
        }

        // Follows the endpoint's topology connector to the adapter's device interface path
        // (e.g. "\\?\USB#VID_CAFE&PID_5D1A&MI_01#...#{guid}\..."). Read-only.
        static string TopologyParentId(IMMDevice device)
        {
            object obj = null;
            IDeviceTopology topology = null;
            IConnector connector = null;
            try
            {
                Guid iid = IID_IDeviceTopology;
                if (device.Activate(ref iid, CLSCTX_ALL, IntPtr.Zero, out obj) != 0 || obj == null)
                    return null;
                topology = (IDeviceTopology)obj;
                uint count;
                if (topology.GetConnectorCount(out count) != 0 || count == 0)
                    return null;
                if (topology.GetConnector(0, out connector) != 0 || connector == null)
                    return null;
                string parent;
                if (connector.GetDeviceIdConnectedTo(out parent) != 0)
                    return null;
                return parent;
            }
            catch (COMException)
            {
                return null;
            }
            catch (InvalidCastException)
            {
                return null;
            }
            finally
            {
                Release(connector);
                if (topology == null)
                    Release(obj);
                else
                    Release(topology);
            }
        }

        static string ReadString(IPropertyStore store, PropertyKey key)
        {
            PropVariant value = new PropVariant();
            if (store.GetValue(ref key, out value) != 0)
                return null;
            try
            {
                if (value.vt == VT_LPWSTR && value.pointerValue != IntPtr.Zero)
                    return Marshal.PtrToStringUni(value.pointerValue);
                return null;
            }
            finally
            {
                PropVariantClear(ref value);
            }
        }

        static IMMDeviceEnumerator CreateEnumerator()
        {
            Type t = Type.GetTypeFromCLSID(CLSID_MMDeviceEnumerator, true);
            return (IMMDeviceEnumerator)Activator.CreateInstance(t);
        }

        static void Check(int hr, string what)
        {
            if (hr < 0)
                throw new COMException(what + " failed (0x" + hr.ToString("X8") + ")", hr);
        }

        static void Release(object o)
        {
            if (o != null && Marshal.IsComObject(o))
                Marshal.ReleaseComObject(o);
        }

        [DllImport("ole32.dll")]
        static extern int PropVariantClear(ref PropVariant pvar);
    }

    // ---- Structures ------------------------------------------------------------------

    [StructLayout(LayoutKind.Sequential)]
    internal struct PropertyKey
    {
        public Guid fmtid;
        public int pid;
        public PropertyKey(Guid fmtid, int pid)
        {
            this.fmtid = fmtid;
            this.pid = pid;
        }
    }

    // Minimal PROPVARIANT (24 bytes on x64); only VT_LPWSTR is read.
    [StructLayout(LayoutKind.Sequential)]
    internal struct PropVariant
    {
        public ushort vt;
        public ushort reserved1;
        public ushort reserved2;
        public ushort reserved3;
        public IntPtr pointerValue;
        public IntPtr extra;
    }

    // ---- MMDevice API ----------------------------------------------------------------

    [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IMMDeviceEnumerator
    {
        [PreserveSig] int EnumAudioEndpoints(int dataFlow, int stateMask, out IMMDeviceCollection devices);
        [PreserveSig] int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice endpoint);
        [PreserveSig] int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string id, out IMMDevice device);
        [PreserveSig] int RegisterEndpointNotificationCallback(IntPtr client);
        [PreserveSig] int UnregisterEndpointNotificationCallback(IntPtr client);
    }

    [ComImport, Guid("0BD7A1BE-7A1A-44DB-8397-CC5392387B5E"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IMMDeviceCollection
    {
        [PreserveSig] int GetCount(out uint count);
        [PreserveSig] int Item(uint index, out IMMDevice device);
    }

    [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IMMDevice
    {
        [PreserveSig] int Activate(ref Guid iid, int clsCtx, IntPtr activationParams,
            [MarshalAs(UnmanagedType.IUnknown)] out object instance);
        [PreserveSig] int OpenPropertyStore(int access, out IPropertyStore properties);
        [PreserveSig] int GetId([MarshalAs(UnmanagedType.LPWStr)] out string id);
        [PreserveSig] int GetState(out int state);
    }

    [ComImport, Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IPropertyStore
    {
        [PreserveSig] int GetCount(out uint count);
        [PreserveSig] int GetAt(uint index, out PropertyKey key);
        [PreserveSig] int GetValue(ref PropertyKey key, out PropVariant value);
        [PreserveSig] int SetValue(ref PropertyKey key, ref PropVariant value);
        [PreserveSig] int Commit();
    }

    // ---- Device topology (read-only parent lookup) -----------------------------------

    [ComImport, Guid("2A07407E-6497-4A18-9787-32F79BD0D98F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IDeviceTopology
    {
        [PreserveSig] int GetConnectorCount(out uint count);
        [PreserveSig] int GetConnector(uint index, out IConnector connector);
        [PreserveSig] int GetSubunitCount(out uint count);
        [PreserveSig] int GetSubunit(uint index, out IntPtr subunit);
        [PreserveSig] int GetPartById(uint id, out IntPtr part);
        [PreserveSig] int GetDeviceId([MarshalAs(UnmanagedType.LPWStr)] out string id);
        [PreserveSig] int GetSignalPath(IntPtr partFrom, IntPtr partTo, int rejectMixedPaths, out IntPtr parts);
    }

    [ComImport, Guid("9c2c4058-23f5-41de-877a-df3af236a09e"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IConnector
    {
        [PreserveSig] int GetConnectorType(out int type);
        [PreserveSig] int GetDataFlow(out int flow);
        [PreserveSig] int ConnectTo(IntPtr connectTo);
        [PreserveSig] int Disconnect();
        [PreserveSig] int IsConnected(out int connected);
        [PreserveSig] int GetConnectedTo(out IConnector connectedTo);
        [PreserveSig] int GetConnectorIdConnectedTo([MarshalAs(UnmanagedType.LPWStr)] out string id);
        [PreserveSig] int GetDeviceIdConnectedTo([MarshalAs(UnmanagedType.LPWStr)] out string id);
    }

    // ---- WASAPI stream interfaces (shared mode) -------------------------
    // Vtable order matches audioclient.h; unused methods are kept as placeholders.

    [ComImport, Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioClient
    {
        [PreserveSig] int Initialize(int shareMode, uint flags, long duration, long period, IntPtr format, IntPtr session);
        [PreserveSig] int GetBufferSize(out uint frames);
        [PreserveSig] int GetStreamLatency(out long latency);
        [PreserveSig] int GetCurrentPadding(out uint frames);
        [PreserveSig] int IsFormatSupported(int shareMode, IntPtr format, out IntPtr closestMatch);
        [PreserveSig] int GetMixFormat(out IntPtr format);
        [PreserveSig] int GetDevicePeriod(out long defaultPeriod, out long minimumPeriod);
        [PreserveSig] int Start();
        [PreserveSig] int Stop();
        [PreserveSig] int Reset();
        [PreserveSig] int SetEventHandle(IntPtr eventHandle);
        [PreserveSig] int GetService(ref Guid iid, [MarshalAs(UnmanagedType.IUnknown)] out object service);
    }

    [ComImport, Guid("F294ACFC-3146-4483-A7BF-ADDCA7C260E2"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioRenderClient
    {
        [PreserveSig] int GetBuffer(uint frames, out IntPtr data);
        [PreserveSig] int ReleaseBuffer(uint frames, uint flags);
    }

    [ComImport, Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IAudioCaptureClient
    {
        [PreserveSig] int GetBuffer(out IntPtr data, out uint frames, out uint flags, out ulong pos, out ulong qpc);
        [PreserveSig] int ReleaseBuffer(uint frames);
        [PreserveSig] int GetNextPacketSize(out uint frames);
    }
}
