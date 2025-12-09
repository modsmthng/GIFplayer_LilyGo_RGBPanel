/**
 * @file      gifplayer.ino
 * @author    modsmthng
 * @note      Geschwindigkeitsoptimiert: Speicherbereinigung nach GIF-Wechsel. Tip in die Mitte -> nächstes GIF, tip oben -> heller, tip unten -> dunkler.
 */

#include <LilyGo_RGBPanel.h>
#include <LV_Helper.h>
#include <vector> 

#if !LV_USE_GIF
#error "lvgl gif decoder library is not enable!"
#endif

// --- Globale Variablen ---
LilyGo_RGBPanel panel;
std::vector<String> gifFiles; 
int currentGifIndex = -1;     
lv_obj_t *currentImgObj = NULL; 
lv_timer_t *slideShowTimer = NULL; 

// Helligkeitseinstellungen (1-16)
int currentBrightness = 12; 
#define MAX_BRIGHTNESS 16
#define MIN_BRIGHTNESS 1
// Zeit pro Bild in Millisekunden (10000 = 10 Sekunden)
#define SLIDESHOW_INTERVAL 20000 

lv_obj_t *brightnessOverlay = NULL; 


// --- Funktions-Deklarationen ---
void switchNextGif(lv_timer_t * timer);
void scanGifFiles(fs::FS &fs, const char *dirname);


// --- FUNKTIONEN: Overlay und Timer ---

void hideBrightnessOverlay_cb(lv_timer_t * timer) {
    if (brightnessOverlay != NULL) {
        lv_obj_del(brightnessOverlay);
        brightnessOverlay = NULL;
    }
}

void showBrightnessOverlay() {
    if (brightnessOverlay != NULL) {
        lv_obj_del(brightnessOverlay);
        brightnessOverlay = NULL;
    }

    lv_obj_t *cont = lv_obj_create(lv_scr_act());
    lv_obj_set_size(cont, 220, 60);
    lv_obj_center(cont);
    
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE); 
    
    lv_obj_set_style_bg_color(cont, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(cont, LV_OPA_80, LV_PART_MAIN); 
    lv_obj_set_style_border_width(cont, 0, LV_PART_MAIN);
    brightnessOverlay = cont; 

    lv_obj_t *bar = lv_bar_create(cont);
    lv_obj_set_size(bar, 200, 20);
    lv_obj_center(bar);
    
    lv_bar_set_range(bar, 0, MAX_BRIGHTNESS); 
    lv_bar_set_value(bar, currentBrightness, LV_ANIM_OFF); 
    
    lv_obj_t *icon = lv_label_create(cont);
    lv_label_set_text(icon, LV_SYMBOL_CHARGE); 
    lv_obj_align_to(icon, bar, LV_ALIGN_OUT_LEFT_MID, -25, 0);

    lv_timer_create(hideBrightnessOverlay_cb, 4000, NULL);
}

// --- FUNKTIONEN: Helligkeit ---

void increaseBrightness() {
    if (currentBrightness < MAX_BRIGHTNESS) {
        currentBrightness++;
        panel.setBrightness(currentBrightness);
        Serial.printf("Helligkeit erhöht auf: %d\n", currentBrightness);
        showBrightnessOverlay(); 
    }
}

void decreaseBrightness() {
    if (currentBrightness > MIN_BRIGHTNESS) {
        currentBrightness--;
        panel.setBrightness(currentBrightness);
        Serial.printf("Helligkeit gesenkt auf: %d\n", currentBrightness);
        showBrightnessOverlay(); 
    }
}

// --- Event Handler ---

void screen_event_handler(lv_event_t * e) {
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_CLICKED) {
        lv_point_t point;
        lv_indev_get_point(lv_indev_get_act(), &point); 
        int touch_y = point.y;
        int screen_height = panel.height(); 
        int third_height = screen_height / 3;

        if (touch_y < third_height) {
            increaseBrightness();
        } else if (touch_y < 2 * third_height) {
            Serial.println("Display mittig berührt - Wechsel zum nächsten GIF.");
            switchNextGif(NULL); 
        } else {
            decreaseBrightness();
        }
    }
}


// --- Funktion: Führt den Bildwechsel durch ---

void switchNextGif(lv_timer_t * timer) {
    if (gifFiles.empty()) {
        Serial.println("Keine gültigen GIFs gefunden. Wechsel abgebrochen.");
        return;
    }

    unsigned long t1 = millis();
    Serial.printf("\n--- START WECHSEL ---\nFree Heap vor Wechsel: %d bytes\n", ESP.getFreeHeap());

    currentGifIndex++;
    if (currentGifIndex >= gifFiles.size()) {
        currentGifIndex = 0;
    }

    // 1. Altes Objekt löschen
    if (currentImgObj != NULL) {
        lv_obj_del(currentImgObj); 
        currentImgObj = NULL;
    }
    
    unsigned long t2 = millis();
    
    // Aggressive LVGL-Cleanup-Schleife (reduziert Fragmentierung)
    for (int i = 0; i < 5; i++) {
        lv_timer_handler();
        delay(1); 
    }
    
    Serial.printf("Dauer Löschung und Speicher-Cleanup: %lu ms\n", millis() - t2);
    
    String filename = gifFiles[currentGifIndex];
    const char *path = lvgl_helper_get_fs_filename(filename.c_str());
    
    Serial.printf("Lade: %s (Index: %d)\n", path, currentGifIndex);

    // 2. Neues Objekt erstellen
    unsigned long t_load_start = millis();
    currentImgObj = lv_gif_create(lv_scr_act());
    lv_gif_set_src(currentImgObj, path);
    lv_obj_center(currentImgObj); 

    lv_obj_clear_flag(currentImgObj, LV_OBJ_FLAG_SCROLLABLE); 
    lv_obj_add_flag(currentImgObj, LV_OBJ_FLAG_EVENT_BUBBLE); 

    if (slideShowTimer) {
        lv_timer_reset(slideShowTimer);
    }
    
    unsigned long t3 = millis();
    Serial.printf("Dauer Ladevorgang und Allokation: %lu ms\n", t3 - t_load_start);
    Serial.printf("Free Heap nach Wechsel: %d bytes\n--- ENDE WECHSEL ---\n\n", ESP.getFreeHeap());

    delay(1); 
}


// --- Funktion: Scannt die SD-Karte ---

void scanGifFiles(fs::FS &fs, const char *dirname) {
    Serial.printf("Suche GIFs in: %s\n", dirname);
    gifFiles.clear();

    File root = fs.open(dirname);
    if (!root || !root.isDirectory()) return;

    File file = root.openNextFile();
    while (file) {
        if (!file.isDirectory()) {
            String fileName = String(file.name());
            String lowerName = fileName;
            lowerName.toLowerCase(); 
            
            // WICHTIG: Ausschluss von Mac OS X Resource Fork Dateien (._dateiname)
            if (fileName.startsWith("._")) { 
                Serial.print("Ignoriert (Resource Fork): "); Serial.println(fileName);
                file = root.openNextFile();
                continue; // Springe zur nächsten Datei im Loop
            }

            if (lowerName.endsWith(".gif")) {
                if(!fileName.startsWith("/")) fileName = "/" + fileName;
                gifFiles.push_back(fileName);
                Serial.print("Gefunden: "); Serial.println(fileName);
            }
        }
        file = root.openNextFile();
    }
}


// --- Setup und Loop ---

void setup()
{
    Serial.begin(115200);

    if (!panel.begin()) {
        while (1) { Serial.println("Panel Init Failed"); delay(1000); }
    }
    
    if (!panel.installSD()) {
        Serial.println("SD Install Failed");
    }

    beginLvglHelper(panel);
    
    panel.setBrightness(currentBrightness); 

    lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_SCROLLABLE); 
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_black(), LV_PART_MAIN);

    lv_obj_add_event_cb(lv_scr_act(), screen_event_handler, LV_EVENT_CLICKED, NULL);

    scanGifFiles(SD_MMC, "/");

    if (gifFiles.size() > 0) {
        switchNextGif(NULL); 
        slideShowTimer = lv_timer_create(switchNextGif, SLIDESHOW_INTERVAL, NULL);
    } else {
        lv_obj_t *label = lv_label_create(lv_scr_act());
        lv_label_set_text(label, "Keine GIFs gefunden!");
        lv_obj_center(label);
    }
}

void loop()
{
    lv_timer_handler();
    delay(1); 
}