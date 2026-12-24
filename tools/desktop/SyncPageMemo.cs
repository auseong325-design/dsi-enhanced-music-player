namespace DsiMusic.Desktop;

// The photo of a written memo ("1223-2114-p.jpg") in the drawer: a key beside
// the text shows it in the place of the words.
internal sealed partial class StudioForm
{
    private (OpenedNote? Of, string? Photo) memoPhoto;
    private bool memoHooked;

    // Looked up once for each opened memo, not with every picture of the window.
    private string? MemoPhoto(OpenedNote o)
    {
        if (ReferenceEquals(memoPhoto.Of, o)) return memoPhoto.Photo;
        string? photo = o.Text != null && drawer is { } store && DrawerStore.Second(o.Note.File, o.Note.Kind) is { } second && second.EndsWith(".jpg", StringComparison.OrdinalIgnoreCase) && store.Taken(second) ? second : null;
        memoPhoto = (o, photo);
        return photo;
    }

    private void DrawMemoKey(Canvas c, OpenedNote o, RectangleF r)
    {
        if (MemoPhoto(o) == null) return;
        bool shown = o.Picture != null;
        c.Key("note.photo", shown ? T("글", "Text") : T("사진", "Photo"), r, () => { if (shown) HidePhoto(); else ShowPhoto(); }, size: 12);
    }

    private async void ShowPhoto()
    {
        if (opened is not { Text: not null, Picture: null } o || drawer is not { } store || MemoPhoto(o) is not { } photo || !LeaveText()) return;
        if (!memoHooked)
        {
            memoHooked = true;
            // The words are back as soon as they are edited.
            noteBox.ReadOnlyChanged += (_, _) => { if (!noteBox.ReadOnly) HidePhoto(); };
        }
        Bitmap? picture = null;
        Exception? why = null;
        await Task.Run(() =>
        {
            try { picture = NotePicture.Load(DrawerStore.ReadSmall(store.Full(photo), NotePicture.Limit)) ?? throw new DrawerError("사진을 읽지 못했습니다.", "The photo could not be read."); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or OutOfMemoryException or System.Runtime.InteropServices.ExternalException) { why = e; }
        });
        if (closing || IsDisposed || opened != o || o.Picture != null || editing) { picture?.Dispose(); return; }
        if (picture == null) { Notify(NoteError(why!), 6000); return; }
        o.Picture = picture;
        LayoutFiles();
        Invalidate();
    }

    private void HidePhoto()
    {
        if (opened is not { Text: not null, Picture: { } picture } o) return;
        o.Picture = null;
        picture.Dispose();
        if (noteLarge) { noteLarge = false; LayoutDesk(); ShowFiles(); }
        else LayoutFiles();
        Invalidate();
    }
}
