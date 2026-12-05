/* i18n.c - NZEUS Deck's own words in English or Arabic (see i18n.h).
 *
 * One table: the English words as they are written in the code, and their
 * Arabic. To translate something new: write tr("Its English") in the code and
 * add a line here. A format keeps the same %s / %d, in the same order (a test
 * checks it, and that every Arabic letter is in the fonts).
 * The Arabic is Modern Standard Arabic in short phone-menu words; names of
 * programs and things (Python, Wi-Fi, Bluetooth, USB, SD, NZEUS Deck) stay
 * as they are, like Arabic phones keep them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "artext.h"
#include "i18n.h"
#include "settings.h"
#include "theme.h"

/* the invisible left-to-right mark (U+200E): put around a path inside Arabic,
 * it keeps the path's "/" and brackets with it (carreport_text.c) */
#define LRM "\xe2\x80\x8e"

static const struct { const char *en, *ar; } words[] = {
    /* ---- Home: the tiles (home.c) ---- */
    { "Terminal", "الطرفية" },
    { "Files", "الملفات" },
    { "Editor", "المحرر" },
    { "Car", "السيارة" },
    { "Web", "الويب" },
    { "Electronics", "الإلكترونيات" },
    { "Media", "الوسائط" },
    { "Settings", "الإعدادات" },
    { "Retro Games", "ألعاب كلاسيكية" },
    { "Program", "برنامج" },
    /* names: written in Arabic letters too (owner 2026-11-30: "still some English app names") */
    { "Python", "بايثون" },
    { "Arduino", "أردوينو" },
    { "Claude", "كلود" },
    { "Bluetooth", "بلوتوث" },
    { "Wi-Fi", "واي فاي" },
    /* the Tools list (the Y button) */
    { "Tools", "الأدوات" },
    { "Task Manager", "مدير المهام" },
    { "Calculator", "الآلة الحاسبة" },
    { "Notes", "الملاحظات" },
    { "Clock", "الساعة" },
    { "Images", "الصور" },
    { "WhatsApp", "واتساب" },
    { "Probe", "المجس" },
    { "Dev toolbox", "أدوات المطور" },
    { "Health", "صحة الجهاز" },
    { "Bluetooth scanner", "ماسح Bluetooth" },
    { "Update NZEUS Deck", "تحديث NZEUS Deck" },
    { "App Store", "المتجر" },
    { "Screenshot", "لقطة شاشة" },

    /* ---- button hints (nz_hints translates the word after each button) ---- */
    { "Move", "تنقل" },
    { "Open", "فتح" },
    { "Desktop", "سطح المكتب" },
    { "Back", "رجوع" },
    { "Choose", "اختيار" },
    { "Select", "اختيار" },
    { "Cancel", "إلغاء" },
    { "Type", "كتابة" },
    { "Delete", "حذف" },
    { "Done", "تم" },
    { "Search", "بحث" },
    { "Programs", "البرامج" },
    { "Details", "التفاصيل" },
    { "Remove", "إزالة" },
    { "Page", "صفحة" },
    { "Pages", "الصفحات" },
    { "Install", "تثبيت" },
    { "%s\n\nKeep the charger in and leave the App Store open until all updates are done.", "%s\n\nأبق الشاحن متصلاً واترك متجر التطبيقات مفتوحاً حتى تنتهي جميع التحديثات." },
    { "Update all", "تحديث الكل" },
    { "Updating %d of %d: %s...", "جار تحديث %d من %d: %s..." },
    { "Updated %d program", "تم تحديث %d برنامج" },
    { "Updated %d programs", "تم تحديث %d برنامج" },
    { "The selected updates are installed.", "تم تثبيت التحديثات المحددة." },
    { "Update %d program? Keep the charger in.", "تحديث %d برنامج؟ أبق الشاحن متصلاً." },
    { "Update %d programs? Keep the charger in.", "تحديث %d برنامج؟ أبق الشاحن متصلاً." },
    { "Battery is low. Plug in the charger before updating %d program.\nUpdate anyway?", "البطارية منخفضة. صل الشاحن قبل تحديث %d برنامج.\nالتحديث على أي حال؟" },
    { "Battery is low. Plug in the charger before updating %d programs.\nUpdate anyway?", "البطارية منخفضة. صل الشاحن قبل تحديث %d برنامج.\nالتحديث على أي حال؟" },
    { "Install all", "تثبيت الكل" },
    { "Hide from Home", "إخفاء من الرئيسية" },
    { "Show on Home", "إظهار في الرئيسية" },
    { "Open Python", "فتح Python" },
    { "Stop", "إيقاف" },
    { "Repair", "إصلاح" },
    { "Update", "تحديث" },
    { "Pair", "إقران" },
    { "On/off", "تشغيل/إيقاف" },
    { "Switch mode", "تبديل الوضع" },
    { "Send", "إرسال" },
    { "Menu", "القائمة" },
    { "Connect", "اتصال" },
    { "Scroll", "تمرير" },
    { "Clear", "مسح" },
    { "Close", "إغلاق" },
    { "Turbo mode: the second processor (AVP) is ready", "وضع تيربو: المعالج الثاني (AVP) جاهز" },
    { "Turbo mode: the second processor (AVP) does not answer, restart the console", "وضع تيربو: المعالج الثاني (AVP) لا يستجيب، أعد تشغيل الجهاز" },
    { "Turbo mode was turned off: the console did not start in it.", "تم إيقاف وضع تيربو: لم يقلع الجهاز فيه." },
    { "Save", "حفظ" },
    { "Keyboard", "لوحة المفاتيح" },
    { "Refresh", "تحديث القائمة" },
    { "Zoom", "تكبير" },
    { "Play", "تشغيل" },
    { "Pause", "إيقاف مؤقت" },
    { "Next", "التالي" },
    { "Copy", "نسخ" },
    { "Paste", "لصق" },

    /* ---- pop-ups (nzui.c) and messages (ui.c) ---- */
    { "Yes", "نعم" },
    { "No", "لا" },
    { "Power", "الطاقة" },
    { "Shutdown", "إيقاف التشغيل" },
    { "Reboot", "إعادة التشغيل" },
    { "Sleep", "سكون" },
    { "Reboot to Turbo", "إعادة التشغيل بوضع تيربو" },
    { "Reboot to Normal", "إعادة التشغيل بالوضع العادي" },
    { "Turbo mode", "وضع تيربو" },
    { "Info", "معلومات" },
    { "Could not switch the mode, nothing was changed", "تعذر تبديل الوضع، لم يتغير شيء" },
    { "Turbo mode runs the console faster: the processor works at 1188 MHz instead of 900 MHz, and the second processor (AVP) helps to draw the picture in emulators that support it.",
      "وضع تيربو يجعل الجهاز أسرع: يعمل المعالج بسرعة 1188 ميغاهرتز بدلا من 900 ميغاهرتز، ويساعد المعالج الثاني (AVP) في رسم الصورة في المحاكيات التي تدعمه." },
    { "What it is for: games that are too slow in Normal mode, for example PlayStation games, run smoother, often at full speed.",
      "فائدته: الألعاب البطيئة في الوضع العادي، مثل ألعاب بلايستيشن، تعمل بسلاسة أكبر وغالبا بالسرعة الكاملة." },
    { "Floating-point math is done in software in this mode, so some programs can be slower than in Normal mode.",
      "تحسب العمليات الحسابية العشرية بالبرمجيات في هذا الوضع، لذا قد تكون بعض البرامج أبطأ من الوضع العادي." },
    { "Warning: the chip runs faster than it was tested. The console can freeze or restart. The battery drains faster and the console gets warmer.",
      "تحذير: تعمل الشريحة بسرعة أعلى مما تم اختباره. قد يتجمد الجهاز أو يعيد التشغيل. تنفد البطارية أسرع ويصبح الجهاز أكثر سخونة." },
    { "If the console fails to start 3 times in a row in Turbo mode, it goes back to Normal mode by itself.",
      "إذا فشل الجهاز في الإقلاع 3 مرات متتالية في وضع تيربو، فإنه يعود إلى الوضع العادي تلقائيا." },
    { "Shutdown is not possible here", "لا يمكن إيقاف التشغيل هنا" },
    { "Reboot is not possible here", "لا يمكن إعادة التشغيل هنا" },
    { "Sleep is not available here", "السكون غير متاح هنا" },
    { "Desktop mode", "وضع سطح المكتب" },
    { "Handheld mode", "الوضع المحمول" },
    { "%s is coming soon", "سيتوفر %s قريبا" },
    { "Could not save the screenshot", "تعذر حفظ لقطة الشاشة" },
    { "Screenshot saved: shots/%s", "تم حفظ لقطة الشاشة: shots/%s" },

    /* ---- Settings: the sections (app_settings.c) ---- */
    { "Appearance", "المظهر" },
    { "Sound", "الصوت" },
    { "Display", "الشاشة" },
    { "Date & time", "التاريخ والوقت" },
    { "Controls", "التحكم" },
    { "Storage", "التخزين" },
    { "Startup", "بدء التشغيل" },
    { "Remote access", "الوصول عن بعد" },
    { "About", "حول الجهاز" },
    { "Emulators", "المحاكيات" },
    /* the rows */
    { "Theme", "السمة" },
    { "Icons", "الأيقونات" },
    { "Battery", "البطارية" },
    { "Percent", "نسبة مئوية" },
    { "Bars", "أشرطة" },
    /* Settings > Top bar (topbar.c, app_settings.c) */
    { "Top bar", "الشريط العلوي" },
    { "Title", "العنوان" },
    { "Off", "إيقاف" },
    { "Date", "التاريخ" },
    { "Left", "يسار" },
    { "Center", "وسط" },
    { "Right", "يمين" },
    { "12-hour", "12 ساعة" },
    { "24-hour", "24 ساعة" },
    { "Network", "الشبكة" },
    { "When connected", "عند الاتصال" },
    { "Always", "دائمًا" },
    { "Turbo icon", "أيقونة تيربو" },
    { "Color", "ملوّن" },
    { "Static", "ثابت" },
    { "Short", "قصير" },
    { "Long", "طويل" },
    { "Move up", "للأعلى" },
    { "Move down", "للأسفل" },
    { "Change", "تغيير" },
    { "X and Y move the chosen item: higher in the list = further to the right on the top bar.",
      "الزران X وY ينقلان العنصر المحدد: كلما كان أعلى في القائمة كان أقرب إلى اليمين في الشريط العلوي." },
    { "Auto (percent)", "تلقائي (نسبة مئوية)" },
    { "Auto (bars)", "تلقائي (أشرطة)" },
    { "Language", "اللغة" },
    { "Volume", "مستوى الصوت" },
    { "Speaker", "مكبر الصوت" },
    { "Brightness", "السطوع" },
    { "Now", "الآن" },
    { "Day", "اليوم" },
    { "Month", "الشهر" },
    { "Year", "السنة" },
    { "Hour", "الساعة" },
    { "Minute", "الدقيقة" },
    { "Time zone", "المنطقة الزمنية" },
    { "Button repeat", "تكرار الأزرار" },
    { "Switch look", "تبديل الواجهة" },
    { "Vol- / serial pin", "وظيفة الطرف L12" },
    { "Confirm button", "زر التأكيد" },
    { "SD card (Linux data)", "بطاقة SD (بيانات Linux)" },
    { "Memory", "الذاكرة" },
    { "Card health", "حالة البطاقة" },
    { "Compressed memory (zram)", "الذاكرة المضغوطة (zram)" },
    { "Start in", "البدء في" },
    { "SSH server", "خادم SSH" },
    { "Allowed keys", "المفاتيح المسموح بها" },
    { "Wi-Fi networks", "شبكات Wi-Fi" },
    { "Status", "الحالة" },
    { "Join saved networks by itself", "الاتصال بالشبكات المحفوظة تلقائيا" },
    { "Saved networks", "الشبكات المحفوظة" },
    { "Version", "الإصدار" },
    { "Kernel", "النواة" },
    { "Processor", "المعالج" },
    { "Built with", "مبني باستخدام" },
    { "Restart NZEUS Deck", "إعادة تشغيل NZEUS Deck" },
    { "Restart the console", "إعادة تشغيل الجهاز" },
    { "Power off", "إيقاف التشغيل" },
    { "My devices", "أجهزتي" },
    { "Find devices...", "البحث عن أجهزة..." },
    { "USB mode", "وضع USB" },
    { "Emulators app", "تطبيق المحاكيات" },
    { "Emulators app settings", "إعدادات تطبيق المحاكيات" },
    { "Your games", "ألعابك" },
    { "BIOS files", "ملفات BIOS" },
    { "Saves", "ملفات الحفظ" },
    /* the values */
    { "Original", "الأصلية" },
    { "Green CRT", "شاشة خضراء" },
    { "Amber CRT", "شاشة كهرمانية" },
    { "Daylight", "نهارية" },
    { "Midnight", "منتصف الليل" },
    { "Retro Blue", "الزرقاء" },
    { "Glossy", "لامعة" },
    { "Flat", "مسطحة" },
    { "Classic", "كلاسيكية" },
    { "Slow", "بطيء" },
    { "Normal", "عادي" },
    { "Fast", "سريع" },
    { "Home screen", "الشاشة الرئيسية" },
    { "ON", "يعمل" },
    { "On", "يعمل" },
    { "off", "متوقف" },
    { "no sound card", "لا توجد بطاقة صوت" },
    { "always on", "يعمل دائما" },
    { "Off (headphones only)", "متوقف (السماعات فقط)" },
    { "%s to accept", "التأكيد بالزر %s" },
    { "Not here", "غير متوفر هنا" },
    { "Vol- button", "زر خفض الصوت" },
    { "Debug serial line", "خط التصحيح التسلسلي" },
    { "SELECT: handheld / desktop", "زر SELECT: محمول / سطح المكتب" },
    { "hold SELECT, press L1", "امسك SELECT واضغط L1" },
    { "not found", "غير موجودة" },
    { "%.1f GB free of %.1f GB", "المتاح %.1f GB من %.1f GB" },
    { "%ld MB free of %ld MB", "المتاح %ld MB من %ld MB" },
    { "READ-ONLY - restart to repair", "للقراءة فقط - أعد التشغيل للإصلاح" },
    { "OK (writable)", "سليمة (قابلة للكتابة)" },
    { "ON (port 22, keys only)", "يعمل (المنفذ 22، بالمفاتيح فقط)" },
    { "Cable: root@192.168.77.1   Wi-Fi: root@%s", "الكابل: root@192.168.77.1  ،  Wi-Fi: root@%s" },
    { "Cable: root@192.168.77.1   Wi-Fi: not connected", "الكابل: root@192.168.77.1  ،  Wi-Fi: غير متصل" },
    { "%d saved", "المحفوظة: %d" },
    { "none yet", "لا شيء بعد" },
    { "no dongle plugged in", "لا يوجد محول موصول" },
    { "switching on...", "جار التشغيل..." },
    { "%s - getting an address...", "%s - جار الحصول على عنوان..." },
    { "on, not joined", "يعمل، غير متصل" },
    { "starting...", "جار البدء..." },
    { "stopping...", "جار الإيقاف..." },
    { "checking...", "جار الفحص..." },
    { "not installed", "غير مثبت" },
    { "no dongle", "لا يوجد محول" },
    { "switching off...", "جار الإيقاف..." },
    { "%d device, %d connected", "الأجهزة: %d، المتصلة: %d" },
    { "%d devices, %d connected", "الأجهزة: %d، المتصلة: %d" },
    { "PC connection", "الاتصال بالكمبيوتر" },
    { "Unplug the OTG adapter first, with everything on it (the Wi-Fi dongle too). Then choose PC connection.",
      "افصل محول OTG أولا مع كل ما عليه (ومنه دونجل Wi-Fi). ثم اختر الاتصال بالكمبيوتر." },
    { "Devices", "الأجهزة" },
    { "switching...", "جار التبديل..." },
    { "Squeezes memory so more fits in RAM", "تضغط الذاكرة ليتسع المزيد في RAM" },
    { "Starts at the next power-on", "تبدأ عند التشغيل القادم" },
    { "On: %.1f MB squeezed into %.1f MB of RAM", "يعمل: %.1f MB مضغوطة في %.1f MB من RAM" },
    { "SD card: nzeus/games/roms", "بطاقة SD: nzeus/games/roms" },
    { "SD card: nzeus/games/bios", "بطاقة SD: nzeus/games/bios" },
    /* the date (strftime only knows English names) */
    { "Sunday", "الأحد" },
    { "Monday", "الاثنين" },
    { "Tuesday", "الثلاثاء" },
    { "Wednesday", "الأربعاء" },
    { "Thursday", "الخميس" },
    { "Friday", "الجمعة" },
    { "Saturday", "السبت" },
    { "January", "يناير" },
    { "February", "فبراير" },
    { "March", "مارس" },
    { "April", "أبريل" },
    { "May", "مايو" },
    { "June", "يونيو" },
    { "July", "يوليو" },
    { "August", "أغسطس" },
    { "September", "سبتمبر" },
    { "October", "أكتوبر" },
    { "November", "نوفمبر" },
    { "December", "ديسمبر" },
    /* the notes under the rows */
    { "The console has no clock battery: after switching off, the time continues from where it stopped. Set it here.",
      "لا توجد في الجهاز بطارية للساعة: بعد إيقافه يكمل الوقت من حيث توقف. اضبطه من هنا." },
    { "Only keys listed in /root/.ssh/authorized_keys can log in (no passwords). From the PC: ssh nzeus-deck over the USB cable.",
      "لا يدخل إلا من يملك مفتاحا مسجلا في ملف المفاتيح أعلاه (بدون كلمات مرور). من الكمبيوتر: ssh nzeus-deck عبر كابل USB." },
    { "Copy your own games and BIOS files to the SD card (USB cable or the Files app). The App Store never downloads games or BIOS files.",
      "انسخ ألعابك وملفات BIOS إلى بطاقة SD (عبر كابل USB أو تطبيق الملفات). المتجر لا ينزل الألعاب ولا ملفات BIOS أبدا." },
    /* Settings' messages */
    { "Volume: no sound device here", "الصوت: لا يوجد جهاز صوت هنا" },
    { "Speaker: no switch on this system", "مكبر الصوت: لا يوجد مفتاح في هذا النظام" },
    { "Brightness: no backlight device here", "السطوع: لا توجد إضاءة خلفية هنا" },
    { "Could not set the clock", "تعذر ضبط الساعة" },
    { "Not possible on this system", "غير ممكن في هذا النظام" },
    { "Could not switch pin L12", "تعذر تبديل الطرف L12" },
    { "Pin L12 is the debug serial line now", "الطرف L12 الآن خط التصحيح التسلسلي" },
    { "The Vol- button works now", "زر خفض الصوت يعمل الآن" },
    { "Could not save that (is the SD card read-only?)", "تعذر الحفظ (هل بطاقة SD للقراءة فقط؟)" },
    { "Power off is not possible here", "لا يمكن إيقاف التشغيل هنا" },
    { "Restart NZEUS Deck?", "إعادة تشغيل NZEUS Deck؟" },
    { "Restart the console?", "إعادة تشغيل الجهاز؟" },
    { "Turn the console off?", "إيقاف تشغيل الجهاز؟" },
    /* Settings > Bluetooth */
    { "Please wait a moment...", "يرجى الانتظار قليلا..." },
    { "The Bluetooth add-on is not on the SD card", "إضافة Bluetooth غير موجودة على بطاقة SD" },
    { "Switching Bluetooth off...", "جار إيقاف Bluetooth..." },
    { "Starting Bluetooth... (about 10 seconds)", "جار تشغيل Bluetooth... (نحو 10 ثوان)" },
    { "Pairing", "الإقران" },
    { "Find devices", "البحث عن أجهزة" },
    { "Keyboard + mouse", "لوحة مفاتيح + فأرة" },
    { "Mouse", "فأرة" },
    { "Connected", "متصل" },
    { "Not connected", "غير متصل" },
    { "No devices yet", "لا توجد أجهزة بعد" },
    { "Press {accept} to find a keyboard or mouse", "اضغط {accept} للبحث عن لوحة مفاتيح أو فأرة" },
    { "Search again", "البحث مرة أخرى" },
    { "Put the device in pairing mode first", "ضع الجهاز في وضع الإقران أولا" },
    { "searching...", "جار البحث..." },
    { "not a keyboard/mouse (%s)", "ليس لوحة مفاتيح أو فأرة (%s)" },
    { "  -  LE, experimental", "  -  LE، تجريبي" },
    { "strong", "قوية" },
    { "good", "جيدة" },
    { "weak", "ضعيفة" },
    { "very weak", "ضعيفة جدا" },
    { "Switch Bluetooth on first", "شغل Bluetooth أولا" },
    { "Could not start the search", "تعذر بدء البحث" },
    { "Forgetting...", "جار إلغاء الإقران..." },
    { "Busy - try again in a moment", "مشغول - حاول بعد قليل" },
    { "Forget %s?", "إلغاء إقران %s؟" },
    { "Forget", "إلغاء الإقران" },
    { "Disconnect", "قطع الاتصال" },
    { "Disconnecting...", "جار قطع الاتصال..." },
    { "Connecting... (wake the device up)", "جار الاتصال... (أيقظ الجهاز)" },
    { "Still searching - wait a moment", "ما زال البحث جاريا - انتظر قليلا" },
    { "That is not a keyboard or mouse", "هذا ليس لوحة مفاتيح أو فأرة" },
    { "Could not start pairing", "تعذر بدء الإقران" },
    { "Pairing cancelled", "توقف الإقران" },
    { "Only the digits, please (up to 6)", "الأرقام فقط من فضلك (حتى 6)" },
    { "Type the number the device shows", "اكتب الرقم الظاهر على الجهاز" },
    { "Checking the number...", "جار التحقق من الرقم..." },
    { "Type this on the keyboard, then press Enter", "اكتب هذا على لوحة المفاتيح ثم اضغط Enter" },
    { "%.20s typed so far", "كتبت حتى الآن: %.20s" },
    { "Paired. Connecting...", "تم الإقران. جار الاتصال..." },
    { "Paired - connecting...", "تم الإقران - جار الاتصال..." },
    { "Connected - try typing!", "متصل - جرب الكتابة!" },
    { "Pairing did not work", "لم ينجح الإقران" },
    { "Waiting for the device...", "بانتظار الجهاز..." },
    { "Starting Bluetooth...  %.80s", "جار تشغيل Bluetooth...  %.80s" },
    { "Plug the Bluetooth dongle into the USB port, then switch on again.",
      "صل محول Bluetooth بمنفذ USB، ثم شغله مرة أخرى." },
    { "The Bluetooth files are missing from nzeus/bin on the SD card.",
      "ملفات Bluetooth غير موجودة في nzeus/bin على بطاقة SD." },
    { "For keyboards and mice. LE (Bluetooth Smart) devices: experimental.",
      "للوحات المفاتيح والفئران. أجهزة LE (Bluetooth Smart): تجريبية." },
    { "Switch on to use a Bluetooth keyboard or mouse (starting takes about 10 seconds).",
      "شغله لتستخدم لوحة مفاتيح أو فأرة Bluetooth (يستغرق التشغيل نحو 10 ثوان)." },
    { "Working...", "جار العمل..." },
    { "Bluetooth is off: switch it on to connect.", "Bluetooth متوقف: شغله للاتصال." },
    { "Searching... %d of %d s  (put your keyboard in pairing mode)",
      "جار البحث... %d من %d ث  (ضع لوحة المفاتيح في وضع الإقران)" },
    { "Nothing found yet. Is the device in pairing mode?", "لم يعثر على شيء بعد. هل الجهاز في وضع الإقران؟" },
    { "Found %d. Grey ones are not keyboards or mice.", "عثر على %d. الرمادية ليست لوحات مفاتيح أو فئرانا." },
    /* Settings > USB */
    { "Switching to Devices...", "جار التبديل إلى الأجهزة..." },
    { "The USB add-on is not on the SD card", "إضافة USB غير موجودة على بطاقة SD" },
    { "Switching to PC connection...", "جار التبديل إلى الاتصال بالكمبيوتر..." },
    { "Is the PC cable UNPLUGGED? Devices mode puts power on the port: never connect the PC in Devices mode.",
      "هل كابل الكمبيوتر مفصول؟ وضع الأجهزة يضع كهرباء على المنفذ: لا تصل الكمبيوتر أبدا في وضع الأجهزة." },
    { "On the PC: ssh nzeus-deck (USB network) or the serial port. For a Wi-Fi/Bluetooth dongle, keyboard or stick: UNPLUG the PC cable, then choose Devices.",
      "على الكمبيوتر: ssh nzeus-deck (شبكة USB) أو المنفذ التسلسلي. لمحول Wi-Fi أو Bluetooth أو لوحة مفاتيح أو ذاكرة: افصل كابل الكمبيوتر أولا، ثم اختر الأجهزة." },
    { "The USB files are missing (/usr/local/lib/nzeus/deck-bin).",
      "ملفات USB مفقودة (" LRM "/usr/local/lib/nzeus/deck-bin" LRM ")." },
    { "Devices: plug in the OTG adapter. NEVER plug the PC in now. Back to the PC: unplug all USB devices, choose PC connection, then connect the cable. Every power-on starts in PC mode.",
      "الأجهزة: صل محول OTG. لا تصل الكمبيوتر الآن أبدا. للعودة إلى الكمبيوتر: افصل كل أجهزة USB، واختر الاتصال بالكمبيوتر، ثم صل الكابل. كل تشغيل يبدأ في وضع الكمبيوتر." },

    /* ---- the App Store (app_appstore.c, appstore.c) ---- */
    { "Installed", "المثبتة" },
    { "Tested", "المجربة" },
    { "NZEUS apps", "تطبيقات NZEUS" },
    { "Games", "الألعاب" },
    { "Internet", "الإنترنت" },
    { "Programming", "البرمجة" },
    { "Electronics & Radio", "الإلكترونيات والراديو" },
    { "Science & Math", "العلوم والرياضيات" },
    { "Sound & Video", "الصوت والفيديو" },
    { "Search: %s", "بحث: %s" },
    { "community app - ", "تطبيق مجتمعي - " },
    { "update", "تحديث" },
    { "installed", "مثبت" },
    { "%s: %s program", "%s - البرامج: %s" },
    { "%s: %s programs", "%s - البرامج: %s" },
    { "Page %d of %d", "صفحة %d من %d" },
    { "Please wait until it is done", "يرجى الانتظار حتى ينتهي" },
    { "The app itself", "التطبيق نفسه" },
    { "The %d %s not installed yet, %s", "%d من %s غير مثبتة بعد، %s" },
    { "emulators", "المحاكيات" },
    { "parts", "الأجزاء" },
    { "Parts", "الأجزاء" },
    { "This program is no longer in the App Store list: an update took it out, so it may not work on this console.\n\nPress Y to remove it.",
      "لم يعد هذا البرنامج في قائمة المتجر: أزاله تحديث، لذا قد لا يعمل على هذا الجهاز.\n\nاضغط Y لإزالته." },
    { "%s\n\nBy %s, a community developer (not part of Debian or NZEUS Deck)\nLicense %s   Version %s (tested on the console)   %s",
      "%s\n\nمن %s، مطور من المجتمع (ليس جزءا من Debian أو NZEUS Deck)\nالترخيص %s   الإصدار %s (مجرب على الجهاز)   %s" },
    { "\n\nYour games go in:  %s/%s\nBIOS files (if needed):  %s",
      "\n\nضع ألعابك في:  " LRM "%s/%s" LRM "\nملفات BIOS (عند الحاجة):  " LRM "%s" LRM },
    { "\n\nYour games go in:  %s/<system>\nBIOS files (if needed):  %s",
      "\n\nضع ألعابك في:  " LRM "%s/<system>" LRM "\nملفات BIOS (عند الحاجة):  " LRM "%s" LRM },
    { "\n\n%s: %d of %d installed", "\n\n%s: %d من %d مثبتة" },
    { "\n\nA newer version was tested. Press {accept} to update.", "\n\nجربنا إصدارا أحدث. اضغط {accept} للتحديث." },
    { "\n\nInstalled. %s", "\n\nمثبت. %s" },
    { "On the Home screen.", "موجود في الشاشة الرئيسية." },
    { "Hidden from the Home screen.", "مخفي من الشاشة الرئيسية." },
    { "%s\n\n%s\n\nSize %s     Version %s     %s", "%s\n\n%s\n\nالحجم %s     الإصدار %s     %s" },
    { "Tested: tried on a real NZEUS Deck.", "مجرب: جربناه على جهاز NZEUS Deck حقيقي." },
    { "Should run: a Debian program for this console, not tried on one yet.",
      "يفترض أن يعمل: برنامج Debian لهذا الجهاز، لم نجربه عليه بعد." },
    { "\n\nUse it in Python:  import %s", "\n\nاستخدمه في Python:  import %s" },
    { "Starting", "جار البدء" },
    { "Getting Debian's list of programs (first time only, about a minute)",
      "جار جلب قائمة برامج Debian (أول مرة فقط، نحو دقيقة)" },
    { "Downloading", "جار التنزيل" },
    { "Installing", "جار التثبيت" },
    { "Checking...", "جار الفحص..." },
    { "Working out what removing %s involves. This takes about 20 seconds.",
      "جار معرفة ما تشمله إزالة %s. يستغرق ذلك نحو 20 ثانية." },
    { "Getting Debian's list of programs. First time only, about a minute.",
      "جار جلب قائمة برامج Debian. أول مرة فقط، نحو دقيقة." },
    { "Working out what %s needs. This takes about 30 seconds.", "جار معرفة ما يحتاجه %s. يستغرق ذلك نحو 30 ثانية." },
    { "Another install or removal is running. Please wait until it is done.",
      "يجري تثبيت أو إزالة أخرى. يرجى الانتظار حتى تنتهي." },
    { "Installing %d of %d: %s...", "جار تثبيت %d من %d: %s..." },
    { "Installing %s...", "جار تثبيت %s..." },
    { "%s\n\nKeep the charger in. Closing the App Store doesn't stop it.",
      "%s\n\nأبق الشاحن موصولا. إغلاق المتجر لا يوقفه." },
    { "Removing %s...", "جار إزالة %s..." },
    { "Please wait until it is done.", "يرجى الانتظار حتى ينتهي." },
    { "Repairing...", "جار الإصلاح..." },
    { "Finishing the interrupted install. Please wait until it is done.",
      "جار إكمال التثبيت الذي انقطع. يرجى الانتظار حتى ينتهي." },
    { "Removed: %s", "تمت الإزالة: %s" },
    { "Its Home screen tile is gone too.", "وأزيلت أيقونته من الشاشة الرئيسية أيضا." },
    { "Installed: %d %s", "تم التثبيت: %d من %s" },
    { "Press {accept} to open %s.", "اضغط {accept} لفتح %s." },
    { "Installed: %s", "تم التثبيت: %s" },
    { "Use it in Python:  import %s\n\nPress {accept} to open Python.", "استخدمه في Python:  import %s\n\nاضغط {accept} لفتح Python." },
    { "Next: press {back} and add its emulators on its page (Install all).\n\nPress {accept} to open it. Its tile is on the Home screen, and Settings has an Emulators page.",
      "التالي: اضغط {back} وأضف محاكياته من صفحته (تثبيت الكل).\n\nاضغط {accept} لفتحه. أيقونته في الشاشة الرئيسية، وفي الإعدادات صفحة للمحاكيات." },
    { "%s%s%s%sPress {accept} to open %s.", "%s%s%s%sاضغط {accept} لفتح %s." },
    { "Your games for it go in nzeus/games/roms/", "ضع ألعابه في nzeus/games/roms/" },
    { " on the SD card.", " على بطاقة SD." },
    { "Copy your own games to the SD card, folder nzeus/games/roms/%s (USB or the Files app).\n\nPress {accept} to open it.",
      "انسخ ألعابك إلى بطاقة SD، في المجلد nzeus/games/roms/%s (عبر USB أو تطبيق الملفات).\n\nاضغط {accept} لفتحه." },
    { "Press {accept} to open it. It has a tile on the Home screen too.", "اضغط {accept} لفتحه. له أيقونة في الشاشة الرئيسية أيضا." },
    { "Could not remove %s", "تعذرت إزالة %s" },
    { "Could not repair", "تعذر الإصلاح" },
    { "Could not install %s", "تعذر تثبيت %s" },
    { "An install was interrupted", "انقطع أحد التثبيتات" },
    { "Press {accept} to repair it. This finishes the install, or undoes it, so programs can be installed again.",
      "اضغط {accept} لإصلاحه. هذا يكمل التثبيت أو يتراجع عنه، لتتمكن من تثبيت البرامج مجددا." },
    { "The program list is missing. Update NZEUS Deck to get it back.", "قائمة البرامج مفقودة. حدث NZEUS Deck لاستعادتها." },
    { "That is not a program name.", "هذا ليس اسم برنامج." },
    { "Could not start the App Store helper (is nzeus-apps.sh on the card?)",
      "تعذر تشغيل مساعد المتجر (هل nzeus-apps.sh على البطاقة؟)" },
    { "It stopped without an answer. Details are in nzeus/appstore/last.log.",
      "توقف دون إجابة. التفاصيل في nzeus/appstore/last.log." },
    { "No answer from the App Store helper (nzeus-apps.sh).", "لا إجابة من مساعد المتجر (nzeus-apps.sh)." },
    { "Repaired", "تم الإصلاح" },
    { "Remove %s?\nThis also removes %d other package%s that need%s it: %.120s%s",
      "إزالة %s؟\nسيزيل هذا أيضا %d من الحزم الأخرى%s التي تحتاجه%s: %.120s%s" },
    { "Remove %s?\nYour games, BIOS files and saves are kept.", "إزالة %s؟\nستبقى ألعابك وملفات BIOS وملفات الحفظ." },
    { "Remove %s?\nIts Home screen tile goes too.", "إزالة %s؟\nستزال أيقونته من الشاشة الرئيسية أيضا." },
    { "%s %s?\nFrom a community developer (%s). It downloads %s and uses %s of the card.",
      "%s %s؟\nمن مطور من المجتمع (%s). ينزل %s ويستخدم %s من البطاقة." },
    { "Install %s?\nIt is on the card already: this adds it to the App Store. Keep the charger in.",
      "تثبيت %s؟\nإنه على البطاقة بالفعل: هذا يضيفه إلى المتجر. أبق الشاحن موصولا." },
    { "Install %s?\nIt downloads %s and uses %s of the card, with %d more package%s it needs. Keep the charger in.",
      "تثبيت %s؟\nينزل %s ويستخدم %s من البطاقة، مع %d من الحزم الإضافية%s التي يحتاجها. أبق الشاحن موصولا." },
    { "Install %s?\nIt downloads %s and uses %s of the card. Keep the charger in.",
      "تثبيت %s؟\nينزل %s ويستخدم %s من البطاقة. أبق الشاحن موصولا." },
    { "Battery is low. Plug in the charger before installing.\nInstall anyway?",
      "البطارية منخفضة. صل الشاحن قبل التثبيت.\nهل تريد التثبيت على أي حال؟" },
    { "Install all %d %s?\nFrom a community developer (%s). About %s. Keep the charger in.",
      "تثبيت كل %d من %s؟\nمن مطور من المجتمع (%s). نحو %s. أبق الشاحن موصولا." },
    { "Only programs installed by the App Store can be removed", "يمكن إزالة البرامج التي ثبتها المتجر فقط" },
    { "One moment: checking what is installed", "لحظة: جار فحص ما هو مثبت" },
    { "This program is no longer in the App Store list. Y removes it.", "لم يعد هذا البرنامج في قائمة المتجر. Y يزيله." },
    { "Nothing found for \"%.40s\"", "لا نتائج عن \"%.40s\"" },
    { "Search for a program", "البحث عن برنامج" },
    { "Removing - please wait until it is done", "جار الإزالة - يرجى الانتظار حتى تنتهي" },
    { "Repairing - please wait until it is done", "جار الإصلاح - يرجى الانتظار حتى ينتهي" },
    { "Installing - please wait until it is done", "جار التثبيت - يرجى الانتظار حتى ينتهي" },
    /* ---- added with the beta 5 features: videos (MPlayer), installing again,
     * game controllers, Bluetooth headphones, copying games over USB ---- */
    { "Installed. Media uses it to play your videos: press {accept} to open Media's Videos.",
      "مثبت. يستخدمه تطبيق الوسائط لتشغيل الفيديو: اضغط {accept} لفتح الفيديو في الوسائط." },
    { "Media uses it to play your videos full screen (Media > Videos). No graphics chip: small videos (up to 640 x 480) play best.",
      "يستخدمه تطبيق الوسائط لتشغيل الفيديو بملء الشاشة (الوسائط > الفيديو). لا توجد شريحة رسوميات: الفيديو الصغير (حتى 640 x 480) يعمل أفضل." },
    { "Media can't play videos until it is installed again.", "لا يمكن للوسائط تشغيل الفيديو حتى يثبت مرة أخرى." },
    { "Media can play videos now.\n\nPress {accept} to open Media's Videos.",
      "يمكن للوسائط تشغيل الفيديو الآن.\n\nاضغط {accept} لفتح الفيديو في الوسائط." },
    { "Installed again: %d program", "أعيد التثبيت: %d برنامج" },
    { "Installed again: %d programs", "أعيد التثبيت: %d من البرامج" },
    { "Installed again: %d of %d programs", "أعيد التثبيت: %d من %d برامج" },
    { "They are back, and so are their Home screen tiles.", "عادت البرامج، وعادت أيقوناتها في الشاشة الرئيسية أيضا." },
    { "Could not install: %s\n\n%s\n\nThe App Store offers it again the next time it opens.",
      "تعذر تثبيت: %s\n\n%s\n\nسيعرضه المتجر مرة أخرى عند فتحه في المرة القادمة." },
    { "Could not install: %s\n\n%s\n\nThe App Store offers them again the next time it opens.",
      "تعذر تثبيت: %s\n\n%s\n\nسيعرضها المتجر مرة أخرى عند فتحه في المرة القادمة." },
    { "Controllers", "وحدات التحكم" },
    { "None connected", "لا شيء متصل" },
    { "Game controller", "وحدة تحكم ألعاب" },
    { "Output", "الإخراج" },
    { "Off (Bluetooth plays)", "مغلق (يعمل Bluetooth)" },
    { "No Bluetooth headphones paired: Settings > Bluetooth > Find devices",
      "لا توجد سماعات Bluetooth مقترنة: الإعدادات > Bluetooth > البحث عن أجهزة" },
    { "Bluetooth headphones or speakers: pair them in Settings > Bluetooth > Find devices, then choose them here.",
      "سماعات أو مكبرات صوت Bluetooth: اقرنها في الإعدادات > Bluetooth > البحث عن أجهزة، ثم اخترها هنا." },
    { "The sound plays on %s; the console's speaker is off. If they disconnect, the speaker plays again.",
      "الصوت يعمل على %s، مكبر صوت الجهاز مغلق. إذا انقطع الاتصال، يعمل مكبر الصوت مرة أخرى." },
    { "The speaker plays until %s is connected.%s%s", "يعمل مكبر الصوت حتى يتصل %s.%s%s" },
    { "Headphones / speaker  -  %s", "سماعات / مكبر صوت  -  %s" },
    { "Headphones / speaker (sound)", "سماعات / مكبر صوت (الصوت)" },
    { "not used for sound", "لا يستخدم للصوت" },
    { "Playing the sound", "يشغل الصوت" },
    { "Chosen for sound", "مختار للصوت" },
    { "Use for sound", "استخدمه للصوت" },
    { "Use the speaker instead", "استخدم مكبر الصوت بدلا منه" },
    { "Sound: the speaker", "الصوت: مكبر الصوت" },
    { "Sound goes to it when it is connected", "يذهب الصوت إليه عند اتصاله" },
    { "Paired - the sound now plays on it", "تم الإقران - الصوت يعمل عليه الآن" },
    { "Connected - try the buttons!", "متصل - جرب الأزرار!" },
    { "That is not a keyboard, mouse, game controller or headphones", "هذا ليس لوحة مفاتيح أو فأرة أو وحدة تحكم أو سماعات" },
    { "Press {accept} to find a keyboard, mouse, controller or headphones",
      "اضغط {accept} للبحث عن لوحة مفاتيح أو فأرة أو وحدة تحكم أو سماعات" },
    { "can't be used here (%s)", "لا يمكن استخدامه هنا (%s)" },
    { "For keyboards, mice, game controllers and headphones. LE (Bluetooth Smart) devices: experimental.",
      "للوحات المفاتيح والفئران ووحدات التحكم والسماعات. أجهزة LE (Bluetooth Smart): تجريبية." },
    { "Switch on to use a Bluetooth keyboard, mouse, controller or headphones (starting takes about 10 seconds).",
      "شغله لاستخدام لوحة مفاتيح أو فأرة أو وحدة تحكم أو سماعات Bluetooth (يستغرق التشغيل نحو 10 ثوان)." },
    { "Found %d. Grey ones can't be used here.", "عثر على %d. الرمادية لا يمكن استخدامها هنا." },
    { "On the PC: add games with add-games.bat or a card reader. ssh nzeus-deck (USB network) or the serial port. For a Wi-Fi/Bluetooth dongle, keyboard or stick: UNPLUG the PC cable, then choose Devices.",
      "على الكمبيوتر: أضف الألعاب عبر add-games.bat أو قارئ بطاقات. أو ssh nzeus-deck (شبكة USB) أو المنفذ التسلسلي. لمحول Wi-Fi/Bluetooth أو لوحة مفاتيح أو ذاكرة: افصل كابل الكمبيوتر، ثم اختر الأجهزة." },
};
#define WORD_COUNT ((int)(sizeof words / sizeof words[0]))

int i18n_count(void) { return WORD_COUNT; }
const char *i18n_english(int i) { return i >= 0 && i < WORD_COUNT ? words[i].en : ""; }
const char *i18n_arabic(int i) { return i >= 0 && i < WORD_COUNT ? words[i].ar : ""; }

/* ---------------------------------------------------------------- the language */

int i18n_lang(void) { return !strcmp(settings_get("language", "en"), "ar") ? LANG_AR : LANG_EN; }
int i18n_rtl(void) { return i18n_lang() == LANG_AR; }
const char *i18n_name(int lang) { return lang == LANG_AR ? "العربية" : "English"; }
const char *tr_s(int n) { return i18n_rtl() || n == 1 ? "" : "s"; }

const char *tr(const char *english)
{
    if (!english || i18n_lang() != LANG_AR) return english;
    for (int i = 0; i < WORD_COUNT; i++)          /* (a few hundred short words: a plain search is quick) */
        if (!strcmp(words[i].en, english)) return words[i].ar;
    return english;                                /* not translated yet: English */
}

static void (*listeners[8])(void);
static int listener_count;

static void tell_listeners(void)
{
    for (int i = 0; i < listener_count; i++) listeners[i]();
}

/* a new theme: Arabic labels have a copy of the old theme's font, so they are drawn again */
static void theme_changed(void)
{
    if (i18n_rtl()) tell_listeners();
}

void i18n_on_change(void (*fn)(void))
{
    static int theme_hooked;
    if (!theme_hooked) { theme_on_change(theme_changed); theme_hooked = 1; }
    for (int i = 0; i < listener_count; i++) if (listeners[i] == fn) return;   /* already listening */
    if (listener_count < 8) listeners[listener_count++] = fn;
}

void i18n_set(int lang)
{
    if (lang < 0 || lang >= LANG_COUNT || lang == i18n_lang()) return;
    settings_set("language", lang == LANG_AR ? "ar" : "en");
    tell_listeners();                              /* every screen draws its words again */
}

/* ---------------------------------------------------------------- labels */

/* What an Arabic label was given (in reading order) and the width it was cut
 * to: kept with the label (freed with it), so the same text is not drawn
 * again and tests can read the words. */
typedef struct { int width; char text[]; } Given;

static void given_free(lv_event_t *e) { free(lv_event_get_user_data(e)); }
static Given *given_of(lv_obj_t *l) { return lv_obj_get_event_user_data(l, given_free); }

static void given_set(lv_obj_t *l, const char *text, int width)
{
    Given *old = given_of(l);
    if (old) { lv_obj_remove_event_cb_with_user_data(l, given_free, old); free(old); }
    if (!text) return;
    Given *g = malloc(sizeof *g + strlen(text) + 1);
    if (!g) return;
    g->width = width;
    strcpy(g->text, text);
    lv_obj_add_event_cb(l, given_free, LV_EVENT_DELETE, g);
}

void i18n_label(lv_obj_t *l, const char *text)
{
    if (!l || !text) return;
    Given *old = given_of(l);
    if (!artext_has_arabic(text)) {                 /* English, a name, a number: as it is */
        if (old) {                                  /* (it showed Arabic: its own font back) */
            lv_text_align_t align = lv_obj_get_style_text_align(l, 0);
            given_set(l, NULL, 0);
            artext_set(l, text, 0);
            if (align == LV_TEXT_ALIGN_CENTER) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        } else if (strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
        return;
    }
    /* how wide it may be: a label with a width wraps (or is cut with "...") */
    lv_label_long_mode_t mode = lv_label_get_long_mode(l);
    int width = 0;
    if (lv_obj_get_style_width(l, 0) != LV_SIZE_CONTENT && (mode == LV_LABEL_LONG_WRAP || mode == LV_LABEL_LONG_DOT)) {
        lv_obj_update_layout(l);
        width = lv_obj_get_content_width(l);
        if (width < 0) width = 0;
    }
    if (old && old->width == width && !strcmp(old->text, text)) return;   /* drawn like this already */
    lv_text_align_t align = lv_obj_get_style_text_align(l, 0);
    if (mode == LV_LABEL_LONG_DOT && width > 0) artext_set_line(l, text, width);
    else artext_set_paras(l, text, width);
    /* a centred label stays centred; any other reads from the right */
    lv_obj_set_style_text_align(l, align == LV_TEXT_ALIGN_CENTER ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_RIGHT, 0);
    given_set(l, text, width);
}

void i18n_label_framed(lv_obj_t *l, const char *left, const char *text, const char *right)
{
    char whole[400];
    if (!l || !text) return;
    snprintf(whole, sizeof whole, "%s%s%s", left, text, right);
    if (!artext_has_arabic(text)) { i18n_label(l, whole); return; }   /* English: one plain line */
    Given *old = given_of(l);
    if (old && !strcmp(old->text, whole)) return;  /* drawn like this already */
    /* the Arabic alone is put right to left, then the signs go around it as they are */
    lv_obj_remove_local_style_prop(l, LV_STYLE_TEXT_FONT, 0);
    const lv_font_t *f = artext_font_for(lv_obj_get_style_text_font(l, 0), text);
    lv_obj_set_style_text_font(l, f, 0);
    char *drawn = artext_layout(text, f, lv_obj_get_style_text_letter_space(l, 0), 0, artext_starts_arabic(text));
    char line[800];
    snprintf(line, sizeof line, "%s%s%s", left, drawn ? drawn : text, right);
    free(drawn);
    lv_label_set_text(l, line);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    given_set(l, whole, 0);
}

const char *i18n_label_text(lv_obj_t *l)
{
    if (!l) return "";
    Given *g = given_of(l);
    return g ? g->text : lv_label_get_text(l);
}
