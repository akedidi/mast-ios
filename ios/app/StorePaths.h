// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Native boundary validation. No path or argument is interpreted by a shell.
static BOOL frontend_environment_id(NSString *identifier) {
    if (![identifier isKindOfClass:NSString.class] || !identifier.length || identifier.length > 80 || [identifier containsString:@".."] ) return NO;
    NSCharacterSet *allowed = [NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_"];
    return [identifier rangeOfCharacterFromSet:allowed.invertedSet].location == NSNotFound;
}
static BOOL frontend_inside(NSString *path, NSString *root) {
    NSString *base = root.stringByStandardizingPath.stringByResolvingSymlinksInPath;
    NSString *resolved = path.stringByStandardizingPath.stringByResolvingSymlinksInPath;
    return [resolved isEqualToString:base] || [resolved hasPrefix:[base stringByAppendingString:@"/"]];
}
static NSString *frontend_container_root(NSString *identifier) {
    if (!frontend_environment_id(identifier)) return nil;
    NSString *documents = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents"];
    NSString *root = [documents stringByAppendingPathComponent:[identifier isEqualToString:@"legacy"] ? @"Windows" : [@"Containers" stringByAppendingPathComponent:identifier]];
    BOOL directory = NO;
    return frontend_inside(root, documents) && [NSFileManager.defaultManager fileExistsAtPath:root isDirectory:&directory] && directory ? root : nil;
}
static NSString *frontend_program_path(NSString *identifier) {
    if (![identifier isKindOfClass:NSString.class] || !identifier.length || identifier.length > 2048) return nil;
    if ([identifier isEqualToString:@"@system/msiexec.exe"]) return [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"MastResources/system/Windows/System32/msiexec.exe"];
    NSString *documents = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents"], *root, *relative;
    if ([identifier hasPrefix:@"@windows/"]) { root = [documents stringByAppendingPathComponent:@"Windows"]; relative = [identifier substringFromIndex:9]; }
    else if ([identifier hasPrefix:@"@container/"]) {
        NSString *rest = [identifier substringFromIndex:11]; NSRange slash = [rest rangeOfString:@"/"];
        if (slash.location == NSNotFound) return nil;
        NSString *env = [rest substringToIndex:slash.location];
        if ([env isEqualToString:@"legacy"] || !(root = frontend_container_root(env))) return nil;
        relative = [rest substringFromIndex:slash.location + 1];
    } else { if ([identifier hasPrefix:@"@"] || [identifier hasPrefix:@"/"]) return nil; root = [documents stringByAppendingPathComponent:@"Programs"]; relative = identifier; }
    if (!relative.length || [relative containsString:@"\\"] || [relative containsString:@":"] || [relative rangeOfString:[NSString stringWithFormat:@"%C",(unichar)0]].location != NSNotFound) return nil;
    for (NSString *part in [relative componentsSeparatedByString:@"/"]) if (!part.length || [part hasPrefix:@".."]) return nil;
    NSString *file = [root stringByAppendingPathComponent:relative];
    BOOL directory = NO;
    return [NSFileManager.defaultManager fileExistsAtPath:file isDirectory:&directory] && !directory &&
           frontend_inside(root, documents) && frontend_inside(file, root) ? file : nil;
}
static NSString *frontend_game_folder(id value, NSString *file) {
    if (![value isKindOfClass:NSString.class]) return nil;
    NSString *relative = value;
    if (!relative.length || relative.length > 2048 || [relative hasPrefix:@"/"] ||
        [relative containsString:@"\\"] || [relative containsString:@":"] ||
        [relative rangeOfString:[NSString stringWithFormat:@"%C", (unichar)0]].location != NSNotFound) return nil;
    for (NSString *part in [relative componentsSeparatedByString:@"/"])
        if (!part.length || [part isEqualToString:@"."] || [part hasPrefix:@".."]) return nil;
    NSString *programs = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents/Programs"];
    NSString *root = [programs stringByAppendingPathComponent:relative];
    NSString *canonical = root.stringByStandardizingPath.stringByResolvingSymlinksInPath;
    NSString *base = programs.stringByStandardizingPath.stringByResolvingSymlinksInPath;
    BOOL directory = NO;
    return [canonical hasPrefix:[base stringByAppendingString:@"/"]] &&
           frontend_inside(file, canonical) &&
           [NSFileManager.defaultManager fileExistsAtPath:canonical isDirectory:&directory] && directory ? canonical : nil;
}
static BOOL frontend_is_msi(const char *path) {
    unsigned char bytes[8], signature[] = {0xd0,0xcf,0x11,0xe0,0xa1,0xb1,0x1a,0xe1};
    int f = open(path, O_RDONLY | O_CLOEXEC); if (f < 0) return NO;
    BOOL ok = pread(f, bytes, 8, 0) == 8 && !memcmp(bytes, signature, 8); close(f); return ok;
}

// The launcher writes the original core choices format into its own support
// directory; other launches restore the caller's original override/default.
static BOOL frontend_choices_file(id value) {
    if (![value isKindOfClass:NSString.class]) return NO;
    NSString *root = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Mast/LauncherChoices"];
    NSDictionary *attributes = [NSFileManager.defaultManager attributesOfItemAtPath:value error:nil];
    return frontend_inside(value, NSHomeDirectory()) && frontend_inside(value, root)
        && [attributes[NSFileType] isEqual:NSFileTypeRegular] && [attributes[NSFileSize] unsignedLongLongValue] <= 256 * 1024
        && [NSFileManager.defaultManager isReadableFileAtPath:value];
}
static void frontend_apply_choices(NSString *choices) {
    static NSString *original;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *given = getenv("MAST_CHOICES");
        original = given ? [NSString stringWithUTF8String:given] : nil;
    });
    NSString *path = choices.length ? choices : original;
    if (path) setenv("MAST_CHOICES", path.UTF8String, 1);
    else unsetenv("MAST_CHOICES");
}
