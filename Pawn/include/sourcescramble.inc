// Minimal declarations of the SourceScramble public API used by this helper.
// Upstream: https://github.com/nosoop/SMExt-SourceScramble
// The runtime extension itself is a separate dependency.
#if defined __sourcescramble_ext_included
 #endinput
#endif
#define __sourcescramble_ext_included
methodmap MemoryPatch < Handle
{
    public static native MemoryPatch CreateFromConf(Handle gameconf, const char[] name);
    public native bool Validate();
    public native bool Enable();
    public native void Disable();
};
public Extension __ext_sourcescramble =
{
    name = "Source Scramble",
    file = "sourcescramble.ext",
    autoload = 1,
    required = 0
};
public void __ext_sourcescramble_SetNTVOptional()
{
    MarkNativeAsOptional("MemoryPatch.CreateFromConf");
    MarkNativeAsOptional("MemoryPatch.Validate");
    MarkNativeAsOptional("MemoryPatch.Enable");
    MarkNativeAsOptional("MemoryPatch.Disable");
}
