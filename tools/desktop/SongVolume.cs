using System.Runtime.InteropServices;
using DSiMusic;

namespace DsiMusic.Desktop;

/// <summary>The volume keys of a keyboard, pressed for a DSi that has none of its own over Wi-Fi. Windows does the rest.</summary>
internal static class SongVolume
{
    private const ushort Mute = 0xAD, Down = 0xAE, Up = 0xAF;
    // A step is 2 % in Windows, so this is all of it.
    internal const int Most = 50;

    internal static (ushort Key, int Times) Keys(SongCommand wish) => wish.Kind == ReplyKind.Mute ? (Mute, 1) :
        wish.Steps < 0 ? (Down, Math.Min(-wish.Steps, Most)) : (Up, Math.Min(wish.Steps, Most));

    internal static void Press(SongCommand wish)
    {
        var (key, times) = Keys(wish);
        Send(key, times);
    }

    /// <summary>How many of the 2 x times events Windows took.</summary>
    internal static int Send(ushort key, int times)
    {
        var all = new Input[2 * times];
        for (int i = 0; i < all.Length; i++) all[i] = new() { Type = 1, Key = key, Flags = (i & 1) == 0 ? 0u : 2u };
        return all.Length == 0 ? 0 : (int)SendInput((uint)all.Length, all, Marshal.SizeOf<Input>());
    }

    // INPUT with its KEYBDINPUT. The mouse has the largest part of the union.
    [StructLayout(LayoutKind.Explicit, Size = 40)]
    private struct Input
    {
        [FieldOffset(0)] public uint Type;
        [FieldOffset(8)] public ushort Key;
        [FieldOffset(12)] public uint Flags;
    }
    [DllImport("user32.dll")]
    private static extern uint SendInput(uint count, Input[] inputs, int size);
}
