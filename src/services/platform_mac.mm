// The launcher on macOS (platform.h): what needs AppKit, Foundation, IOKit or CommonCrypto.

#include "platform.h"

#import <AppKit/AppKit.h>
#import <CommonCrypto/CommonDigest.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#import <DiskArbitration/DiskArbitration.h>
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOKit/graphics/IOGraphicsTypes.h>
#import <Metal/Metal.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <sys/mount.h>
#include <sys/sysctl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

NSString* String(const std::string& text) {
  NSString* s = [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
  return s ? s : @"";
}

// Each character by itself: a mapping to several ("ß" -> "SS") leaves it as it was, as Windows' does.
void MapCase(wchar_t* text, DWORD size, bool upper) {
  for (DWORD i = 0; i < size; ++i) {
    const uint32_t c = uint32_t(text[i]);
    if (c < 0x80) {
      if (upper ? (c >= 'a' && c <= 'z') : (c >= 'A' && c <= 'Z')) text[i] = wchar_t(c ^ 0x20);
      continue;
    }
    if (c > 0xFFFF || (c >= 0xD800 && c < 0xE000)) continue;
    @autoreleasepool {
      const unichar unit = unichar(c);
      NSString* one = [NSString stringWithCharacters:&unit length:1];
      NSString* mapped = upper ? one.uppercaseString : one.lowercaseString;
      if (mapped.length == 1) text[i] = wchar_t([mapped characterAtIndex:0]);
    }
  }
}

std::string SystemValue(const char* name) {
  char value[256] = {};
  size_t size = sizeof(value) - 1;
  return sysctlbyname(name, value, &size, nullptr, 0) == 0 ? std::string(value) : std::string();
}

}  // namespace

DWORD CharLowerBuffW(wchar_t* text, DWORD size) {
  MapCase(text, size, false);
  return size;
}

DWORD CharUpperBuffW(wchar_t* text, DWORD size) {
  MapCase(text, size, true);
  return size;
}

int NormalizeString(int form, const wchar_t* text, int size, wchar_t* out, int out_size) {
  @autoreleasepool {
    NSString* s = String(launcher::platform::Utf8(std::wstring(text, size_t(size))));
    NSString* apart = form == NormalizationKD ? s.decomposedStringWithCompatibilityMapping
                                              : s.decomposedStringWithCanonicalMapping;
    const std::wstring wide = launcher::platform::Wide(apart.UTF8String ? apart.UTF8String : "");
    if (out_size == 0) return int(wide.size());
    if (wide.size() > size_t(out_size)) return 0;
    std::copy(wide.begin(), wide.end(), out);
    return int(wide.size());
  }
}

WORD GetUserDefaultUILanguage() {
  const std::string tag = launcher::platform::PreferredLanguage();
  struct Entry {
    const char* code;
    WORD id;
  };
  constexpr Entry kEntries[] = {{"de", LANG_GERMAN},   {"es", LANG_SPANISH}, {"fr", LANG_FRENCH},     {"it", LANG_ITALIAN},
                                {"ja", LANG_JAPANESE}, {"ko", LANG_KOREAN},  {"pt", LANG_PORTUGUESE}, {"pl", LANG_POLISH},
                                {"ru", LANG_RUSSIAN}};
  if (tag.rfind("zh", 0) == 0) {
    const bool traditional = tag.find("Hant") != std::string::npos || tag.find("TW") != std::string::npos ||
                             tag.find("HK") != std::string::npos;
    return WORD(LANG_CHINESE | (traditional ? SUBLANG_CHINESE_TRADITIONAL : SUBLANG_CHINESE_SIMPLIFIED) << 10);
  }
  for (const Entry& entry : kEntries) {
    if (tag.rfind(entry.code, 0) == 0) return entry.id;
  }
  return LANG_ENGLISH;
}

namespace launcher::platform {

std::filesystem::path ExecutablePath() {
  static const std::filesystem::path path = [] {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size + 1, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) return std::filesystem::path();
    std::error_code ec;
    std::filesystem::path real = std::filesystem::canonical(buffer.data(), ec);
    return ec ? std::filesystem::path(buffer.data()) : real;
  }();
  return path;
}

namespace {

std::filesystem::path SearchPath(NSSearchPathDirectory directory) {
  @autoreleasepool {
    NSArray<NSString*>* paths = NSSearchPathForDirectoriesInDomains(directory, NSUserDomainMask, YES);
    return paths.count ? std::filesystem::path(paths.firstObject.UTF8String) : std::filesystem::path();
  }
}

}  // namespace

std::filesystem::path DocumentsFolder() {
  const std::filesystem::path path = SearchPath(NSDocumentDirectory);
  return path.empty() ? HomeFolder() / "Documents" : path;
}

std::filesystem::path ApplicationSupportFolder() {
  const std::filesystem::path path = SearchPath(NSApplicationSupportDirectory);
  return path.empty() ? HomeFolder() / "Library" / "Application Support" : path;
}

std::string PreferredLanguage() {
  @autoreleasepool {
    NSString* language = NSLocale.preferredLanguages.firstObject;
    if (!language) return "en-US";
    std::string tag = language.UTF8String;
    // The region, when the language has none ("es" with the region set to Mexico).
    NSString* region = [NSLocale.currentLocale objectForKey:NSLocaleCountryCode];
    if (region && tag.find('-') == std::string::npos) tag += "-" + std::string(region.UTF8String);
    return tag;
  }
}

std::string UserName() {
  @autoreleasepool {
    NSString* name = NSFullUserName();
    if (name.length == 0) name = NSUserName();
    return name ? std::string(name.UTF8String) : std::string();
  }
}

std::string DateText(std::time_t time, const char* locale, const char* pattern) {
  @autoreleasepool {
    NSDateFormatter* formatter = [NSDateFormatter new];
    formatter.locale = [NSLocale localeWithLocaleIdentifier:@(locale)];
    formatter.dateFormat = @(pattern);
    NSString* text = [formatter stringFromDate:[NSDate dateWithTimeIntervalSince1970:NSTimeInterval(time)]];
    return text ? std::string(text.UTF8String) : std::string();
  }
}

int CompareNames(const std::string& a, const std::string& b) {
  @autoreleasepool {
    return int([String(a) localizedStandardCompare:String(b)]);
  }
}

bool IsLetter(uint32_t character) {
  return [NSCharacterSet.letterCharacterSet longCharacterIsMember:character];
}

bool MotionWanted() { return !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }

std::string ProcessorName() { return SystemValue("machdep.cpu.brand_string"); }

std::string SystemText() {
  return "macOS " + SystemValue("kern.osproductversion") + " (" + SystemValue("kern.osversion") + "), " +
         SystemValue("hw.model") + ", " + ProcessorName();
}

uint64_t AvailableMemory() {
  vm_statistics64_data_t statistics = {};
  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&statistics), &count) !=
      KERN_SUCCESS) {
    return 0;
  }
  // Free, and what the system gives up at once: file pages and what programs marked as droppable.
  return (uint64_t(statistics.free_count) + statistics.inactive_count + statistics.purgeable_count) * vm_kernel_page_size;
}

std::string GraphicsName() {
  @autoreleasepool {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    return device ? std::string(device.name.UTF8String) : std::string();
  }
}

std::vector<Display> Displays() {
  std::vector<Display> displays;
  @autoreleasepool {
    CGDirectDisplayID ids[16];
    uint32_t count = 0;
    if (CGGetOnlineDisplayList(16, ids, &count) != kCGErrorSuccess) return displays;
    for (uint32_t i = 0; i < count; ++i) {
      if (CGDisplayMirrorsDisplay(ids[i]) != kCGNullDirectDisplay) continue;  // as SDL
      Display d;
      d.primary = CGDisplayIsMain(ids[i]);
      const CGRect bounds = CGDisplayBounds(ids[i]);
      d.work_left = int(bounds.origin.x);
      d.work_top = int(bounds.origin.y);
      d.work_right = int(bounds.origin.x + bounds.size.width);
      d.work_bottom = int(bounds.origin.y + bounds.size.height);
      for (NSScreen* screen in NSScreen.screens) {
        if ([screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue] != ids[i]) continue;
        d.name = screen.localizedName.UTF8String ? screen.localizedName.UTF8String : "";
        // AppKit's rectangles go up from the primary's bottom.
        const CGFloat height = NSScreen.screens.firstObject.frame.size.height;
        const NSRect work = screen.visibleFrame;
        d.work_left = int(work.origin.x);
        d.work_right = int(work.origin.x + work.size.width);
        d.work_top = int(height - (work.origin.y + work.size.height));
        d.work_bottom = int(height - work.origin.y);
      }
      if (CGDisplayModeRef current = CGDisplayCopyDisplayMode(ids[i])) {
        d.pixels_width = int(CGDisplayModeGetPixelWidth(current));
        d.pixels_height = int(CGDisplayModeGetPixelHeight(current));
        if (CGDisplayModeGetRefreshRate(current) > 1.0) d.refresh = CGDisplayModeGetRefreshRate(current);
        CGDisplayModeRelease(current);
      }
      // Every mode's size in points, and the panel's own pixels: a scaled mode ("looks like") draws more than those, and
      // the game's exclusive fullscreen takes them (the SDK's native mode).
      NSDictionary* options = @{(__bridge NSString*)kCGDisplayShowDuplicateLowResolutionModes : @YES};
      if (CFArrayRef modes = CGDisplayCopyAllDisplayModes(ids[i], (__bridge CFDictionaryRef)options)) {
        for (CFIndex k = 0; k < CFArrayGetCount(modes); ++k) {
          auto mode = (CGDisplayModeRef)CFArrayGetValueAtIndex(modes, k);
          const std::pair<int, int> size{int(CGDisplayModeGetWidth(mode)), int(CGDisplayModeGetHeight(mode))};
          if (std::find(d.modes.begin(), d.modes.end(), size) == d.modes.end()) d.modes.push_back(size);
          if (CGDisplayModeGetIOFlags(mode) & kDisplayModeNativeFlag) {
            d.pixels_width = int(CGDisplayModeGetPixelWidth(mode));
            d.pixels_height = int(CGDisplayModeGetPixelHeight(mode));
          }
        }
        CFRelease(modes);
      }
      displays.push_back(std::move(d));
    }
  }
  std::stable_partition(displays.begin(), displays.end(), [](const Display& d) { return d.primary; });
  return displays;
}

std::string VolumeKey(const std::filesystem::path& folder, bool* spinning) {
  *spinning = false;
  @autoreleasepool {
    NSURL* url = [NSURL fileURLWithPath:String(folder.string())];
    NSString* uuid = nil;
    [url getResourceValue:&uuid forKey:NSURLVolumeUUIDStringKey error:nil];
    struct statfs volume = {};
    if (statfs(folder.c_str(), &volume) == 0) {
      // Its medium: IOKit's "Device Characteristics" of the disk it is on.
      if (DASessionRef session = DASessionCreate(nullptr)) {
        if (DADiskRef disk = DADiskCreateFromBSDName(nullptr, session, volume.f_mntfromname)) {
          if (io_service_t media = DADiskCopyIOMedia(disk)) {
            CFTypeRef value = IORegistryEntrySearchCFProperty(media, kIOServicePlane, CFSTR("Device Characteristics"),
                                                              nullptr, kIORegistryIterateRecursively | kIORegistryIterateParents);
            if (value && CFGetTypeID(value) == CFDictionaryGetTypeID()) {
              NSString* medium = ((__bridge NSDictionary*)value)[@"Medium Type"];
              *spinning = [medium isEqualToString:@"Rotational"];
            }
            if (value) CFRelease(value);
            IOObjectRelease(media);
          }
          CFRelease(disk);
        }
        CFRelease(session);
      }
    }
    return uuid ? std::string(uuid.UTF8String) : std::string();
  }
}

std::filesystem::path SystemFont(const char* name) {
  @autoreleasepool {
    CTFontDescriptorRef wanted = CTFontDescriptorCreateWithNameAndSize((__bridge CFStringRef) @(name), 16.0);
    if (!wanted) return {};
    // Only the font of that name, not the one the system would show in its place.
    NSSet* mandatory = [NSSet setWithObject:(__bridge NSString*)kCTFontNameAttribute];
    CTFontDescriptorRef found = CTFontDescriptorCreateMatchingFontDescriptor(wanted, (__bridge CFSetRef)mandatory);
    CFRelease(wanted);
    if (!found) return {};
    NSURL* url = CFBridgingRelease(CTFontDescriptorCopyAttribute(found, kCTFontURLAttribute));
    CFRelease(found);
    return url.path ? std::filesystem::path(url.path.UTF8String) : std::filesystem::path();
  }
}

bool OpenInSystem(const std::string& path_or_url) {
  @autoreleasepool {
    NSString* text = String(path_or_url);
    NSURL* url = [text hasPrefix:@"/"] ? [NSURL fileURLWithPath:text] : [NSURL URLWithString:text];
    return url && [NSWorkspace.sharedWorkspace openURL:url];
  }
}

bool MoveToTrash(const std::filesystem::path& path) {
  @autoreleasepool {
    return [NSFileManager.defaultManager trashItemAtURL:[NSURL fileURLWithPath:String(path.string())]
                                       resultingItemURL:nil
                                                  error:nil];
  }
}

Sha256::Sha256() : context_(new CC_SHA256_CTX) { CC_SHA256_Init(static_cast<CC_SHA256_CTX*>(context_)); }
Sha256::~Sha256() { delete static_cast<CC_SHA256_CTX*>(context_); }

void Sha256::Add(const void* data, size_t size) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  while (size) {
    const size_t part = std::min<size_t>(size, 1u << 30);
    CC_SHA256_Update(static_cast<CC_SHA256_CTX*>(context_), bytes, CC_LONG(part));
    bytes += part;
    size -= part;
  }
}

bool Sha256::Finish(uint8_t digest[32]) { return CC_SHA256_Final(digest, static_cast<CC_SHA256_CTX*>(context_)) == 1; }

bool Process::WindowShown() const {
  if (pid_ <= 0) return false;
  CFArrayRef windows = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
                                                  kCGNullWindowID);
  if (!windows) return false;
  bool found = false;
  for (CFIndex i = 0, n = CFArrayGetCount(windows); i < n && !found; ++i) {
    auto info = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(windows, i));
    int owner = 0;
    int layer = -1;
    auto owner_number = static_cast<CFNumberRef>(CFDictionaryGetValue(info, kCGWindowOwnerPID));
    auto layer_number = static_cast<CFNumberRef>(CFDictionaryGetValue(info, kCGWindowLayer));
    if (owner_number) CFNumberGetValue(owner_number, kCFNumberIntType, &owner);
    if (layer_number) CFNumberGetValue(layer_number, kCFNumberIntType, &layer);
    CGRect bounds = CGRectZero;
    if (auto rect = static_cast<CFDictionaryRef>(CFDictionaryGetValue(info, kCGWindowBounds))) {
      CGRectMakeWithDictionaryRepresentation(rect, &bounds);
    }
    // The game's window or an alert of its own (a different version of default.xex), not a menu or a helper of one pixel.
    found = owner == pid_ && layer >= 0 && bounds.size.width >= 100 && bounds.size.height >= 60;
  }
  CFRelease(windows);
  return found;
}

void Activate() {
  @autoreleasepool {
    [NSApp activateIgnoringOtherApps:YES];
  }
}

void LetActivate(uint32_t process, bool now) {
  @autoreleasepool {
    if (@available(macOS 14.0, *)) {
      if (NSRunningApplication* other = [NSRunningApplication runningApplicationWithProcessIdentifier:pid_t(process)]) {
        [NSApp yieldActivationToApplication:other];
        if (now && NSApp.active) [other activateFromApplication:NSRunningApplication.currentApplication options:0];
      }
    }
  }
}

void ShowInDock(bool shown) {
  @autoreleasepool {
    [NSApp setActivationPolicy:shown ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory];
  }
}

std::string FrontProgram() {
  @autoreleasepool {
    NSRunningApplication* front = NSWorkspace.sharedWorkspace.frontmostApplication;
    if (!front) return "no program";
    NSString* name = front.localizedName ? front.localizedName : @"?";
    return std::string(name.UTF8String) + " (process " + std::to_string(front.processIdentifier) + ")";
  }
}

}  // namespace launcher::platform
