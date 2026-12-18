/*---------------------------------------------------------*\
| OpenRGBMouseSyncPlugin.cpp                                |
|                                                           |
|  Dwukierunkowa synchronizacja podswietlenia OpenRGB       |
|  z myszka (AJAZZ AJ139 PRO / Redragon M914 NIX).          |
\*---------------------------------------------------------*/

#include "OpenRGBMouseSyncPlugin.h"

#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QSignalBlocker>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <regex>
#include <string>
#include <vector>

/*---------------------------------------------------------*\
| Efekty (odpowiadaja trybom sprzetowym myszki)              |
\*---------------------------------------------------------*/
enum MouseSyncEffect
{
    EFFECT_STATIC = 0,
    EFFECT_BREATHING,
    EFFECT_RAINBOW,
    EFFECT_SPECTRUM,
    EFFECT_COLOR_WAVE,
    EFFECT_COLORFUL_BREATHING,
    EFFECT_OFF
};

static const double MS_PI = 3.14159265358979323846;

static bool effect_is_animated(int effect)
{
    return effect == EFFECT_BREATHING
        || effect == EFFECT_RAINBOW
        || effect == EFFECT_SPECTRUM
        || effect == EFFECT_COLOR_WAVE
        || effect == EFFECT_COLORFUL_BREATHING;
}

static const char* effect_name(int effect)
{
    switch(effect)
    {
        case EFFECT_BREATHING:          return "breathing";
        case EFFECT_RAINBOW:            return "rainbow";
        case EFFECT_SPECTRUM:           return "spectrum";
        case EFFECT_COLOR_WAVE:         return "color-wave";
        case EFFECT_COLORFUL_BREATHING: return "colorful-breathing";
        case EFFECT_OFF:                return "off";
        default:                        return "static";
    }
}

static std::string to_lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

/* prosty log diagnostyczny do %APPDATA%\OpenRGB\MouseSync.log */
static void ms_log(const QString& msg)
{
    QString dir = QDir::fromNativeSeparators(QString::fromLocal8Bit(qgetenv("APPDATA"))) + "/OpenRGB";
    QDir().mkpath(dir);
    QFile f(dir + "/MouseSync.log");
    if(f.open(QIODevice::Append | QIODevice::Text))
    {
        QTextStream ts(&f);
        ts << QDateTime::currentDateTime().toString("HH:mm:ss.zzz") << " " << msg << "\n";
    }
}

static QString color_to_string(unsigned int color)
{
    return QString("%1,%2,%3").arg(RGBGetRValue(color)).arg(RGBGetGValue(color)).arg(RGBGetBValue(color));
}

/* nazwa trybu myszki (OpenRGB) -> efekt */
static int mode_name_to_effect(const std::string& name)
{
    std::string n = to_lower(name);
    if(n.find("colorful") != std::string::npos) return EFFECT_COLORFUL_BREATHING;
    if(n.find("breath")   != std::string::npos) return EFFECT_BREATHING;
    if(n.find("rainbow")  != std::string::npos) return EFFECT_RAINBOW;
    if(n.find("spectrum") != std::string::npos) return EFFECT_SPECTRUM;
    if(n.find("wave")     != std::string::npos) return EFFECT_COLOR_WAVE;
    if(n.find("off")      != std::string::npos) return EFFECT_OFF;
    return EFFECT_STATIC;
}

/*---------------------------------------------------------*\
| Kolory                                                     |
\*---------------------------------------------------------*/
static unsigned int clamp_byte(double v)
{
    if(v < 0.0)   v = 0.0;
    if(v > 255.0) v = 255.0;
    return (unsigned int)(v + 0.5);
}

static unsigned int scale_color(unsigned int color, double factor)
{
    if(factor < 0.0) factor = 0.0;
    if(factor > 1.0) factor = 1.0;
    return ToRGBColor(clamp_byte(RGBGetRValue(color) * factor),
                      clamp_byte(RGBGetGValue(color) * factor),
                      clamp_byte(RGBGetBValue(color) * factor));
}

static unsigned int hsv_color(double hue, double sat, double val)
{
    if(hue < 0.0 || hue >= 1.0) hue = hue - std::floor(hue);
    if(sat < 0.0) sat = 0.0;
    if(sat > 1.0) sat = 1.0;
    if(val < 0.0) val = 0.0;
    if(val > 1.0) val = 1.0;

    double f = hue * 6.0;
    int    i = (int)std::floor(f);
    double p = val * (1.0 - sat);
    double q = val * (1.0 - (f - i) * sat);
    double t = val * (1.0 - (1.0 - (f - i)) * sat);

    double r = 0.0, g = 0.0, b = 0.0;
    switch(i % 6)
    {
        case 0: r = val; g = t;   b = p;   break;
        case 1: r = q;   g = val; b = p;   break;
        case 2: r = p;   g = val; b = t;   break;
        case 3: r = p;   g = q;   b = val; break;
        case 4: r = t;   g = p;   b = val; break;
        default:r = val; g = p;   b = q;   break;
    }
    return ToRGBColor(clamp_byte(r * 255.0), clamp_byte(g * 255.0), clamp_byte(b * 255.0));
}

/* kolor pojedynczej diody w chwili t; speed/brightness: 1-10 (skala myszki) */
static unsigned int evaluate_effect(int effect, double t, int pos, int length,
                                    unsigned int base, int speed, int brightness)
{
    int sp = speed < 1 ? 1 : (speed > 10 ? 10 : speed);
    int br = brightness < 1 ? 1 : (brightness > 10 ? 10 : brightness);

    double rate   = 0.20 + 0.70 * (double)(sp - 1) / 9.0;
    double bright = (double)br / 10.0;
    double along  = (double)pos / (double)(length > 1 ? length - 1 : 1);

    switch(effect)
    {
        case EFFECT_OFF:
            return 0;

        case EFFECT_STATIC:
            return scale_color(base, bright);

        case EFFECT_BREATHING:
        {
            double pulse = 0.5 - 0.5 * std::cos(2.0 * MS_PI * rate * t);
            return scale_color(base, bright * (0.12 + 0.88 * pulse));
        }

        case EFFECT_SPECTRUM:
            return hsv_color(rate * t, 1.0, bright);

        case EFFECT_RAINBOW:
            return hsv_color(rate * t - along, 1.0, bright);

        case EFFECT_COLOR_WAVE:
        {
            double wave = 0.5 + 0.5 * std::sin(2.0 * MS_PI * (rate * t - along));
            return scale_color(base, bright * (0.10 + 0.90 * wave));
        }

        case EFFECT_COLORFUL_BREATHING:
        {
            double pulse = 0.5 - 0.5 * std::cos(2.0 * MS_PI * rate * t);
            return hsv_color(rate * t, 1.0, bright * (0.15 + 0.85 * pulse));
        }

        default:
            return base;
    }
}

/* buduje komplet kolorow (po jednym na diode) dla calego urzadzenia */
static void render_device(RGBControllerInterface* ctrl, int effect, double t,
                          unsigned int base, int speed, int brightness,
                          std::vector<unsigned int>& out)
{
    unsigned int led_count = ctrl->GetLEDCount();
    out.assign(led_count, 0);
    std::vector<char> covered(led_count, 0);

    unsigned int zone_count = ctrl->GetZoneCount();
    for(unsigned int z = 0; z < zone_count; z++)
    {
        unsigned int start = ctrl->GetZoneStartIndex(z);
        unsigned int count = ctrl->GetZoneLEDsCount(z);
        if(count == 0 || start >= led_count) continue;
        if(start + count > led_count) count = led_count - start;
        for(unsigned int p = 0; p < count; p++)
        {
            out[start + p] = evaluate_effect(effect, t, (int)p, (int)count, base, speed, brightness);
            covered[start + p] = 1;
        }
    }

    unsigned int fill = evaluate_effect(effect, t, 0, 1, base, speed, brightness);
    for(unsigned int i = 0; i < led_count; i++)
    {
        if(!covered[i]) out[i] = fill;
    }
}

/* najczestszy kolor urzadzenia (albo kolor trybu, jesli tryb ma kolor wlasny);
   coverage = jaka czesc diod ma ten kolor (1.0 = caly device jednolity) */
static unsigned int dominant_color(RGBControllerInterface* ctrl, bool* usable, double* coverage)
{
    *usable = false;
    if(coverage != nullptr) *coverage = 0.0;
    if(ctrl == nullptr) return 0;

    int mode = ctrl->GetActiveMode();
    if(mode < 0) return 0;

    unsigned int color_mode = ctrl->GetModeColorMode((unsigned int)mode);

    if(color_mode == MODE_COLORS_MODE_SPECIFIC)
    {
        if(ctrl->GetModeColorsCount((unsigned int)mode) > 0)
        {
            *usable = true;
            if(coverage != nullptr) *coverage = 1.0;
            return ctrl->GetModeColor((unsigned int)mode, 0);
        }
        return 0;
    }

    if(color_mode != MODE_COLORS_PER_LED) return 0;

    unsigned int n = ctrl->GetLEDCount();
    if(n == 0) return 0;

    std::vector<unsigned int> vals(n);
    for(unsigned int i = 0; i < n; i++) vals[i] = ctrl->GetColor(i);
    std::sort(vals.begin(), vals.end());

    unsigned int best = vals[0], best_count = 0;
    unsigned int cur  = vals[0], cur_count  = 0;
    for(unsigned int i = 0; i < n; i++)
    {
        if(vals[i] == cur)
        {
            cur_count++;
        }
        else
        {
            if(cur_count > best_count) { best_count = cur_count; best = cur; }
            cur = vals[i];
            cur_count = 1;
        }
    }
    if(cur_count > best_count) { best_count = cur_count; best = cur; }

    *usable = true;
    if(coverage != nullptr) *coverage = (double)best_count / (double)n;
    return best;
}


/*---------------------------------------------------------*\
| Plugin                                                     |
\*---------------------------------------------------------*/
OpenRGBMouseSyncPlugin::OpenRGBMouseSyncPlugin()
{
}

OpenRGBMouseSyncPlugin::~OpenRGBMouseSyncPlugin()
{
    StopAjazzWorker();
    StopMouseWatcher();
    CloseAjazzDevice();
    UnregisterCallbacks();
}

OpenRGBPluginInfo OpenRGBMouseSyncPlugin::GetPluginInfo()
{
    OpenRGBPluginInfo info;

    info.Name               = "Mouse Sync (AJAZZ AJ139 PRO)";
    info.Description        = "Synchronizuje podswietlenie OpenRGB z myszka (AJAZZ AJ139 PRO / Redragon M914 NIX) dwukierunkowo.";
    info.Version            = "1.1.2";
    info.Commit             = "local";
    info.URL                = "";
    info.Location           = OPENRGB_PLUGIN_LOCATION_TOP;
    info.Label              = "Mouse Sync";
    info.TabIconString      = "";
    info.ProtocolVersion    = 0;

    return info;
}

unsigned int OpenRGBMouseSyncPlugin::GetPluginAPIVersion()
{
    return OPENRGB_PLUGIN_API_VERSION;
}

void OpenRGBMouseSyncPlugin::Load(OpenRGBPluginAPIInterface* plugin_api_ptr)
{
    api_ = plugin_api_ptr;

    LoadSettings();

    anim_timer_ = new QTimer(this);
    anim_timer_->setInterval(40); /* ~25 fps */
    connect(anim_timer_, &QTimer::timeout, this, &OpenRGBMouseSyncPlugin::OnAnimFrame);

    tick_timer_ = new QTimer(this);
    tick_timer_->setInterval(interval_ms_);
    connect(tick_timer_, &QTimer::timeout, this, &OpenRGBMouseSyncPlugin::OnTick);
    tick_timer_->start();

    loaded_ = true;
    monotonic_.start();

    StartMouseWatcher();

    ms_log("Load: plugin zaladowany");

    ResolveDevices(true);
}

QWidget* OpenRGBMouseSyncPlugin::GetWidget()
{
    if(widget_ == nullptr)
    {
        widget_ = BuildWidget();
    }
    return widget_;
}

QMenu* OpenRGBMouseSyncPlugin::GetTrayMenu()
{
    if(tray_menu_ == nullptr)
    {
        tray_menu_ = new QMenu("Mouse Sync");

        tray_action_ = tray_menu_->addAction("Synchronizacja z myszka");
        tray_action_->setCheckable(true);
        tray_action_->setChecked(enabled_);

        connect(tray_action_, &QAction::toggled, this, &OpenRGBMouseSyncPlugin::OnEnabledToggled);
    }
    return tray_menu_;
}

void OpenRGBMouseSyncPlugin::Unload()
{
    loaded_ = false;

    if(tick_timer_ != nullptr) tick_timer_->stop();
    if(anim_timer_ != nullptr) anim_timer_->stop();
    anim_running_.store(false);

    UnregisterCallbacks();
    eval_queued_.store(false);

    StopAjazzWorker();
    StopMouseWatcher();
    CloseAjazzDevice();
}

void OpenRGBMouseSyncPlugin::OnProfileAboutToLoad()
{
    if(anim_timer_ != nullptr) anim_timer_->stop();
    anim_running_.store(false);
    need_reapply_ = true;
}

void OpenRGBMouseSyncPlugin::OnProfileLoad(nlohmann::json profile_data)
{
    (void)profile_data;
    last_mouse_ = MouseSnapshot();
    need_reapply_ = true;
    QMetaObject::invokeMethod(this, [this]() { Tick(); }, Qt::QueuedConnection);
}

nlohmann::json OpenRGBMouseSyncPlugin::OnProfileSave()
{
    return nlohmann::json::object();
}

unsigned char* OpenRGBMouseSyncPlugin::OnSDKCommand(unsigned int pkt_id, unsigned char* pkt_data, unsigned int* pkt_size)
{
    (void)pkt_id;
    (void)pkt_data;
    (void)pkt_size;
    return nullptr;
}

void OpenRGBMouseSyncPlugin::ProfileManagerUpdated(unsigned int update_reason)
{
    (void)update_reason;
}

void OpenRGBMouseSyncPlugin::ResourceManagerUpdated(unsigned int update_reason)
{
    (void)update_reason;
    QMetaObject::invokeMethod(this, [this]()
    {
        if(!loaded_) return;
        ResolveDevices(true);
        need_reapply_ = true;
        Tick();
    }, Qt::QueuedConnection);
}

void OpenRGBMouseSyncPlugin::SettingsManagerUpdated(unsigned int update_reason)
{
    (void)update_reason;
}


/*---------------------------------------------------------*\
| Urzadzenia                                                 |
\*---------------------------------------------------------*/
bool OpenRGBMouseSyncPlugin::EnsurePerLed(RGBControllerInterface* ctrl)
{
    if(ctrl == nullptr) return false;

    int mode = ctrl->GetActiveMode();
    if(mode >= 0 && ctrl->GetModeColorMode((unsigned int)mode) == MODE_COLORS_PER_LED)
    {
        return true;
    }

    unsigned int mode_count = ctrl->GetModeCount();
    for(unsigned int m = 0; m < mode_count; m++)
    {
        std::string name = to_lower(ctrl->GetModeName(m));
        if((name == "direct" || name == "custom")
        && (ctrl->GetModeColorMode(m) == MODE_COLORS_PER_LED))
        {
            ms_log(QString("EnsurePerLed: '%1' -> tryb '%2'").arg(QString::fromStdString(ctrl->GetName())).arg(QString::fromStdString(ctrl->GetModeName(m))));
            ctrl->SetActiveMode((int)m);
            return true;
        }
    }

    try
    {
        ctrl->SetCustomMode();
    }
    catch(...)
    {
    }

    mode = ctrl->GetActiveMode();
    return (mode >= 0 && ctrl->GetModeColorMode((unsigned int)mode) == MODE_COLORS_PER_LED);
}

void OpenRGBMouseSyncPlugin::RegisterCallbacks()
{
    registered_controllers_.clear();

    for(size_t i = 0; i < devices_.size(); i++)
    {
        if(devices_[i].ctrl != nullptr)
        {
            devices_[i].ctrl->RegisterUpdateCallback(&OpenRGBMouseSyncPlugin::ControllerUpdateCallback, this);
            registered_controllers_.push_back(devices_[i].ctrl);
        }
    }
}

void OpenRGBMouseSyncPlugin::UnregisterCallbacks()
{
    for(size_t i = 0; i < registered_controllers_.size(); i++)
    {
        try
        {
            static_cast<RGBControllerInterface*>(registered_controllers_[i])->UnregisterUpdateCallback(this);
        }
        catch(...)
        {
        }
    }
    registered_controllers_.clear();
}

void OpenRGBMouseSyncPlugin::ControllerUpdateCallback(void* arg, unsigned int update_reason, void* controller)
{
    (void)update_reason;
    (void)controller;

    OpenRGBMouseSyncPlugin* self = (OpenRGBMouseSyncPlugin*)arg;
    if(self == nullptr || self->api_ == nullptr) return;

    /* podczas animacji ramki wysyla OnAnimFrame; zmiany myszki wykryje tick_timer */
    if(self->anim_running_.load()) return;

    {
        static std::atomic<int> cb_log_count{0};
        int c = cb_log_count.fetch_add(1);
        if(c < 40) ms_log(QString("callback: reason=%1").arg(update_reason));
    }

    if(self->eval_queued_.exchange(true)) return;

    QMetaObject::invokeMethod(self, [self]()
    {
        if(self->loaded_) self->Tick();
        else self->eval_queued_.store(false);
    }, Qt::QueuedConnection);
}


void OpenRGBMouseSyncPlugin::ResolveDevices(bool force)
{
    if(api_ == nullptr) return;

    std::vector<RGBControllerInterface*> list = api_->GetRGBControllers();

    bool changed = force || (list.size() != devices_.size());
    if(!changed)
    {
        for(size_t i = 0; i < list.size(); i++)
        {
            if(devices_[i].ctrl != list[i])
            {
                changed = true;
                break;
            }
        }
    }
    if(!changed) return;

    UnregisterCallbacks();

    if(anim_timer_ != nullptr) anim_timer_->stop();
    anim_running_.store(false);

    devices_.clear();
    mouse_index_ = -1;
    last_mouse_ = MouseSnapshot();
    need_reapply_ = true;

    streaming_            = false;
    last_mouse_change_ms_ = 0;
    stream_last_ms_       = 0;
    mirror_last_ms_       = 0;

    /* wzorzec wykluczen */
    std::regex exclude_re;
    bool       has_exclude = false;
    if(!exclude_pattern_.empty())
    {
        try
        {
            exclude_re = std::regex(exclude_pattern_, std::regex::icase);
            has_exclude = true;
        }
        catch(...)
        {
            has_exclude = false;
        }
    }

    for(size_t i = 0; i < list.size(); i++)
    {
        RGBControllerInterface* ctrl = list[i];
        if(ctrl == nullptr) continue;

        DeviceInfo info;
        info.ctrl = ctrl;

        std::string field = to_lower(ctrl->GetName() + " " + ctrl->GetLocation());
        info.is_mouse = (field.find("m914")     != std::string::npos)
                     || (field.find("ajazz")    != std::string::npos)
                     || (field.find("aj139")    != std::string::npos)
                     || (field.find("redragon") != std::string::npos)
                     || (field.find("25a7")     != std::string::npos);

        if(has_exclude)
        {
            try
            {
                if(std::regex_search(ctrl->GetName(), exclude_re)) info.excluded = true;
            }
            catch(...)
            {
            }
        }

        unsigned int led_count = ctrl->GetLEDCount();
        info.usable = (!info.excluded) && (led_count > 0);

        if(info.usable && !info.is_mouse)
        {
            info.usable = EnsurePerLed(ctrl);
        }

        if(info.is_mouse && mouse_index_ < 0 && led_count > 0)
        {
            mouse_index_ = (int)devices_.size();
        }

        devices_.push_back(info);
    }

    RegisterCallbacks();

    {
        QStringList lines;
        for(size_t i = 0; i < devices_.size(); i++)
        {
            const DeviceInfo& d = devices_[i];
            lines << QString("  #%1 %2 [mouse=%3 excl=%4 usable=%5 leds=%6]")
                         .arg(i)
                         .arg(QString::fromStdString(d.ctrl->GetName()))
                         .arg(d.is_mouse ? 1 : 0)
                         .arg(d.excluded ? 1 : 0)
                         .arg(d.usable ? 1 : 0)
                         .arg(d.ctrl->GetLEDCount());
        }
        ms_log(QString("ResolveDevices: %1 urzadzen, mouse_index=%2\n%3")
                   .arg(devices_.size()).arg(mouse_index_).arg(lines.join("\n")));
    }

    need_reapply_ = true;
    UpdateStatus();
}



OpenRGBMouseSyncPlugin::MouseSnapshot OpenRGBMouseSyncPlugin::ReadMouse(DeviceInfo& info)
{
    MouseSnapshot snap;

    RGBControllerInterface* ctrl = info.ctrl;
    if(ctrl == nullptr) return snap;

    int mode = ctrl->GetActiveMode();
    if(mode < 0) return snap;

    snap.mode_idx  = mode;
    snap.mode_name = ctrl->GetModeName((unsigned int)mode);

    unsigned int color_mode = ctrl->GetModeColorMode((unsigned int)mode);

    if(color_mode == MODE_COLORS_PER_LED && ctrl->GetLEDCount() > 0)
    {
        snap.color = ctrl->GetColor(0);
    }
    else if(color_mode == MODE_COLORS_MODE_SPECIFIC && ctrl->GetModeColorsCount((unsigned int)mode) > 0)
    {
        snap.color = ctrl->GetModeColor((unsigned int)mode, 0);
    }
    else
    {
        snap.color = master_color_;
    }

    unsigned int flags = ctrl->GetModeFlags((unsigned int)mode);
    snap.speed      = (flags & MODE_FLAG_HAS_SPEED)      ? (int)ctrl->GetModeSpeed((unsigned int)mode)      : 5;
    snap.brightness = (flags & MODE_FLAG_HAS_BRIGHTNESS) ? (int)ctrl->GetModeBrightness((unsigned int)mode) : 10;

    /* Predkosc sprzetowa AJAZZ ma 5 poziomow (przechwycone ze sterownika: bajt 10
       pakietu trybu = 1..5, bajt 11 = 0x55 - predkosc). Zakres suwaka w OpenRGB
       bywa rozny (1..5 w forku ajazz-3-modes, 1..10 w standardowym OpenRGB) -
       normalizujemy do 1..10 (animacje programowe) i 1..5 (pakiet AJAZZ). */
    if(flags & MODE_FLAG_HAS_SPEED)
    {
        int sp_min = (int)ctrl->GetModeSpeedMin((unsigned int)mode);
        int sp_max = (int)ctrl->GetModeSpeedMax((unsigned int)mode);
        int sp     = snap.speed;
        if(sp_max <= sp_min)
        {
            snap.speed    = 5;
            snap.hw_speed = 3;
        }
        else
        {
            if(sp < sp_min) sp = sp_min;
            if(sp > sp_max) sp = sp_max;
            int span = sp_max - sp_min;
            snap.speed    = 1 + ((sp - sp_min) * 9 + span / 2) / span;   /* 1..10 */
            snap.hw_speed = 1 + ((sp - sp_min) * 4 + span / 2) / span;   /* 1..5  */
        }
    }
    else
    {
        snap.speed    = 5;
        snap.hw_speed = 5;
    }

    if(snap.speed < 1)  snap.speed = 1;
    if(snap.speed > 10) snap.speed = 10;
    if(snap.hw_speed < 1) snap.hw_speed = 1;
    if(snap.hw_speed > 5) snap.hw_speed = 5;
    if(snap.brightness < 1) snap.brightness = 1;
    if(snap.brightness > 10) snap.brightness = 10;

    snap.valid = true;
    return snap;
}

/*---------------------------------------------------------*\
| Synchronizacja                                             |
\*---------------------------------------------------------*/
void OpenRGBMouseSyncPlugin::OnTick()
{
    Tick();
}

void OpenRGBMouseSyncPlugin::OnAnimFrame()
{
    if(!loaded_ || !enabled_ || !effect_is_animated(active_effect_))
    {
        if(anim_timer_ != nullptr) anim_timer_->stop();
        anim_running_.store(false);
        return;
    }

    ApplyMouseToTargets(true);

    /*-----------------------------------------------------*\
    | Fizyczna mysz AJAZZ ma sprzetowo tylko Steady (01)    |
    | i Breathing (02). Dla pozostalych efektow ustawiamy   |
    | mysz na Steady i strumieniujemy jej kolory animacji   |
    | (taka sama animacja jak na reszcie urzadzen).         |
    \*-----------------------------------------------------*/
    if(active_effect_ != EFFECT_BREATHING)
    {
        double t = anim_clock_.isValid() ? (double)anim_clock_.nsecsElapsed() / 1000000000.0 : 0.0;
        unsigned int mcolor = evaluate_effect(active_effect_, t, 0, 1, master_color_, active_speed_, active_bright_);
        EnqueueAjazz(active_effect_, mcolor, active_bright_, active_hw_speed_);
    }
}

void OpenRGBMouseSyncPlugin::ApplyMouseToTargets(bool animated_frame)
{
    (void)animated_frame;

    double t = anim_clock_.isValid() ? (double)anim_clock_.nsecsElapsed() / 1000000000.0 : 0.0;
    std::vector<unsigned int> colors;

    for(size_t i = 0; i < devices_.size(); i++)
    {
        DeviceInfo& dev = devices_[i];
        if(dev.is_mouse || dev.ctrl == nullptr || dev.excluded || !dev.usable || dev.external) continue;

        EnsurePerLed(dev.ctrl);
        render_device(dev.ctrl, active_effect_, t, master_color_, active_speed_, active_bright_, colors);

        unsigned int n = dev.ctrl->GetLEDCount();
        for(unsigned int led = 0; led < colors.size() && led < n; led++)
        {
            dev.ctrl->SetColor(led, colors[led]);
        }
        dev.ctrl->UpdateLEDs();
    }
}

void OpenRGBMouseSyncPlugin::PushStaticToTargets()
{
    unsigned int color = scale_color(master_color_, (double)active_bright_ / 10.0);
    if(active_effect_ == EFFECT_OFF) color = 0;

    ms_log(QString("PushStaticToTargets: kolor=%1").arg(color_to_string(color)));

    for(size_t i = 0; i < devices_.size(); i++)
    {
        DeviceInfo& dev = devices_[i];
        if(dev.is_mouse || dev.ctrl == nullptr || dev.excluded || !dev.usable || dev.external) continue;

        EnsurePerLed(dev.ctrl);
        unsigned int n = dev.ctrl->GetLEDCount();
        for(unsigned int led = 0; led < n; led++)
        {
            dev.ctrl->SetColor(led, color);
        }
        dev.ctrl->UpdateLEDs();
        dev.pushed_color = color;
        dev.has_pushed = true;
    }
}

void OpenRGBMouseSyncPlugin::SetMouseStatic(unsigned int color)
{
    if(mouse_index_ < 0) return;

    RGBControllerInterface* mouse = devices_[mouse_index_].ctrl;
    if(mouse == nullptr) return;

    ms_log(QString("SetMouseStatic: kolor=%1").arg(color_to_string(color)));

    int static_idx = -1;
    unsigned int mode_count = mouse->GetModeCount();
    for(unsigned int m = 0; m < mode_count; m++)
    {
        if(to_lower(mouse->GetModeName(m)) == "static")
        {
            static_idx = (int)m;
            break;
        }
    }
    if(static_idx < 0) return;

    mouse->SetActiveMode(static_idx);

    unsigned int n = mouse->GetLEDCount();
    for(unsigned int led = 0; led < n; led++)
    {
        mouse->SetColor(led, color);
    }
    mouse->UpdateLEDs();
}


void OpenRGBMouseSyncPlugin::Tick()
{
    eval_queued_.store(false);

    if(!loaded_ || api_ == nullptr) return;

    ResolveDevices(false);

    if(mouse_index_ < 0 || !enabled_)
    {
        UpdateStatus();
        return;
    }

    DeviceInfo&   mouse = devices_[mouse_index_];
    MouseSnapshot snap  = ReadMouse(mouse);
    if(!snap.valid)
    {
        UpdateStatus();
        return;
    }

    bool mouse_changed = (!last_mouse_.valid)
                      || (snap.mode_idx    != last_mouse_.mode_idx)
                      || (snap.mode_name   != last_mouse_.mode_name)
                      || (snap.color       != last_mouse_.color)
                      || (snap.speed       != last_mouse_.speed)
                      || (snap.hw_speed    != last_mouse_.hw_speed)
                      || (snap.brightness  != last_mouse_.brightness);

    if(mouse_changed)
    {
        last_mouse_       = snap;
        master_color_     = snap.color;
        active_effect_    = mode_name_to_effect(snap.mode_name);
        active_speed_     = snap.speed;
        active_hw_speed_  = snap.hw_speed;
        active_bright_    = snap.brightness;
        need_reapply_     = true;

        /* wykrywanie strumienia kolorow (np. wtyczka Effects / animacja) */
        qint64 mnow = monotonic_.isValid() ? monotonic_.elapsed() : 0;
        if(last_mouse_change_ms_ != 0 && (mnow - last_mouse_change_ms_) < 400)
        {
            streaming_      = true;
            stream_last_ms_ = mnow;
        }
        last_mouse_change_ms_ = mnow;

        ms_log(QString("Tick: zmiana myszki tryb='%1' kolor=%2 speed=%3 bright=%4 -> efekt=%5")
                   .arg(QString::fromStdString(snap.mode_name))
                   .arg(color_to_string(snap.color))
                   .arg(snap.speed).arg(snap.brightness)
                   .arg(effect_name(active_effect_)));

        if(effect_is_animated(active_effect_))
        {
            anim_clock_.restart();
            anim_running_.store(true);
            if(anim_timer_ != nullptr && !anim_timer_->isActive()) anim_timer_->start();
        }
        else
        {
            if(anim_timer_ != nullptr) anim_timer_->stop();
            anim_running_.store(false);
        }

        UpdateStatus(QString("zmiana myszki: tryb %1").arg(QString::fromStdString(snap.mode_name)));

        /* fizyczna mysz AJAZZ nie rozumie pakietow sterownika Areson z OpenRGB -
           wysylamy jej natywny protokol AJAZZ (raport feature nr 8) */
        ApplyAjazzToMouse();
    }

    if(effect_is_animated(active_effect_)) return; /* klatki wysyla OnAnimFrame */

    qint64 now_ms = monotonic_.isValid() ? monotonic_.elapsed() : 0;

    /*-----------------------------------------------------*\
    | Strumien kolorow na myszce (np. wtyczka Effects      |
    | sterujaca myszka albo przeciaganie koloru w GUI):     |
    | nie dublujemy "statycznych" pushy na pozostale        |
    | urzadzenia. Po zakonczeniu strumienia dosynchronizo-  |
    | wujemy cele jednym pushem.                            |
    \*-----------------------------------------------------*/
    if(streaming_)
    {
        if((now_ms - stream_last_ms_) < 900)
        {
            if((now_ms - mirror_last_ms_) > 400)   /* to nie jest nasze lustrzenie */
            {
                need_reapply_ = false;
                return;
            }
        }
        else
        {
            streaming_    = false;
            need_reapply_ = true;
        }
    }

    /*-----------------------------------------------------*\
    | Lustrzenie animacji z innych urzadzen na mysz.        |
    | Wtyczka Effects nie obejmuje myszy (1 dioda), wiec    |
    | gdy efekt animuje pozostale urzadzenia, kopiujemy na  |
    | mysz kolor animowanego urzadzenia. Kazde urzadzenie   |
    | szybko zmieniajace kolor jest oznaczone jako          |
    | "color_streaming" - sluzy jako zrodlo koloru i jest    |
    | pomijane w wykrywaniu zmian uzytkownika (adopcji).    |
    | Fizyczna mysz dostaje kolor przez zwykly strumien     |
    | zmian koloru myszki (AJAZZ worker w tle).             |
    \*-----------------------------------------------------*/
    {
        RGBControllerInterface* stream_ctrl  = nullptr;
        unsigned int            stream_color = 0;

        for(size_t i = 0; i < devices_.size(); i++)
        {
            DeviceInfo& d = devices_[i];
            if(d.is_mouse || d.ctrl == nullptr || d.excluded || !d.usable || d.external) continue;

            bool usable = false;
            double coverage = 0.0;
            unsigned int cur = dominant_color(d.ctrl, &usable, &coverage);
            if(!usable) continue;

            if(!d.color_valid)
            {
                d.color_valid     = true;
                d.last_color_seen = cur;
                d.last_color_ms   = now_ms;
                continue;
            }

            if(cur != d.last_color_seen)
            {
                if((now_ms - d.last_color_ms) < 400)
                {
                    d.color_streaming = true;
                }
                d.last_color_seen = cur;
                d.last_color_ms   = now_ms;
            }

            if(d.color_streaming)
            {
                if((now_ms - d.last_color_ms) < 900)
                {
                    if(stream_ctrl == nullptr)  /* pierwsze animowane urzadzenie = zrodlo koloru */
                    {
                        stream_ctrl  = d.ctrl;
                        stream_color = cur;
                    }
                }
                else
                {
                    d.color_streaming = false;
                }
            }
        }

        if(stream_ctrl != nullptr)
        {
            /*-------------------------------------------------*\
            | Kolor z animowanego urzadzenia idzie do fizycznej  |
            | myszki WYLACZNIE natywnym protokolem AJAZZ (watek  |
            | roboczy sam wstrzymuje wysylke, gdy mysz sie rusza |
            | - patrz SendAjazzState).                           |
            |                                                    |
            | NIE WOLNO tu wolac mc->SetColor()/UpdateLEDs() na  |
            | kontrolerze myszki w OpenRGB: RGBController_Areson |
            | wysyla wtedy wlasny raport feature HID do          |
            | odbiornika 2,4 GHz (hid_send_feature_report), a    |
            | firmware AJAZZ po KAZDYM raporcie feature na       |
            | chwile wstrzymuje raportowanie ruchu. Ten strumien |
            | nie byl bramkowany ruchem myszy, wiec kursor       |
            | zacinal sie non stop (~5 raportow HID/s), nawet    |
            | gdy dioda myszki stala (pakiety AJAZZ czekaly na   |
            | bezczynnosc).                                      |
            \*-------------------------------------------------*/
            if(mouse_index_ >= 0 && active_effect_ == EFFECT_STATIC
            && (now_ms - mirror_last_ms_) >= 180)
            {
                mirror_last_ms_ = now_ms;
                master_color_   = stream_color;
                EnqueueAjazz(EFFECT_STATIC, stream_color, active_bright_, active_hw_speed_);
            }
            need_reapply_ = false;
            return;
        }
    }

    /*-----------------------------------------------------*\
    | Najpierw zastosuj biezacy stan (zmiana myszki,        |
    | wymuszenie, ponowienie). Dopiero w kolejnych tickach  |
    | sprawdzamy, czy uzytkownik zmienil inne urzadzenie -  |
    | inaczej "stare" kolory celow bylyby blednie brane    |
    | za sterowanie z zewnatrz.                             |
    \*-----------------------------------------------------*/
    if(need_reapply_)
    {
        need_reapply_ = false;
        PushStaticToTargets();
        return;
    }

    /* dwukierunkowo: uzytkownik zmienil kolor na innym urzadzeniu w GUI */
    if(twoway_)
    {
        unsigned int expected = (active_effect_ == EFFECT_OFF)
            ? 0
            : scale_color(master_color_, (double)active_bright_ / 10.0);

        qint64 now_ms = monotonic_.isValid() ? monotonic_.elapsed() : 0;
        bool   repaint = false;

        for(size_t i = 0; i < devices_.size(); i++)
        {
            DeviceInfo& dev = devices_[i];
            if(dev.is_mouse || dev.ctrl == nullptr || dev.excluded || !dev.usable) continue;
            if(dev.color_streaming) continue;   /* aktualnie animowane (efekt) - nie adoptujemy */

            /* urzadzenie sterowane z zewnatrz (np. Aurora): wracamy do niego co 60 s */
            if(dev.external)
            {
                if(now_ms < dev.external_until_ms) continue;
                dev.external           = false;
                dev.candidate_since_ms = 0;
                repaint                = true;
                ms_log(QString("Tick: probuje ponownie '%1'").arg(QString::fromStdString(dev.ctrl->GetName())));
                continue;
            }

            bool usable = false;
            double coverage = 0.0;
            unsigned int cur = dominant_color(dev.ctrl, &usable, &coverage);

            if(!usable || cur == expected)
            {
                dev.candidate_since_ms = 0;
                continue;
            }

            /* czarny = urzadzenie chwilowo wylaczone; nie przejmujemy go */
            if(cur == 0)
            {
                dev.candidate_since_ms = 0;
                continue;
            }

            /* tylko jednolity kolor to wybor uzytkownika; animacje z innego
               programu (Aurora itp.) maja wiele kolorow naraz */
            bool solid = (coverage >= 0.6);

            if(!solid)
            {
                dev.external           = true;
                dev.external_until_ms  = now_ms + 60000;
                dev.candidate_since_ms = 0;
                ms_log(QString("Tick: '%1' sterowane z zewnatrz (kolor %2, pokrycie %3%) - pomijam na 60 s")
                           .arg(QString::fromStdString(dev.ctrl->GetName()))
                           .arg(color_to_string(cur))
                           .arg((int)(coverage * 100.0)));
                continue;
            }

            /* wymagamy, zeby nowy kolor utrzymal sie co najmniej 0.8 s */
            if(dev.candidate_since_ms != 0 && dev.candidate_color == cur)
            {
                if(now_ms - dev.candidate_since_ms < 800) continue;
            }
            else
            {
                dev.candidate_color    = cur;
                dev.candidate_since_ms = now_ms;
                ms_log(QString("Tick: kandydat na nowy kolor z '%1' = %2")
                           .arg(QString::fromStdString(dev.ctrl->GetName()))
                           .arg(color_to_string(cur)));
                continue;
            }

            /* stabilny, jednolity nowy kolor -> ustaw myszke i cala reszte */
            dev.candidate_since_ms = 0;
            ms_log(QString("Tick: nowy kolor z '%1' = %2 (oczekiwany %3)")
                       .arg(QString::fromStdString(dev.ctrl->GetName()))
                       .arg(color_to_string(cur))
                       .arg(color_to_string(expected)));
            master_color_  = cur;
            active_effect_ = EFFECT_STATIC;
            SetMouseStatic(cur);

            last_mouse_ = ReadMouse(mouse);
            if(last_mouse_.valid)
            {
                active_speed_  = last_mouse_.speed;
                active_bright_ = last_mouse_.brightness;
            }
            ApplyAjazzToMouse();    /* fizyczna mysz dostaje adoptowany kolor */
            need_reapply_ = false;
            PushStaticToTargets();
            UpdateStatus(QString("nowy kolor z: %1").arg(QString::fromStdString(dev.ctrl->GetName())));
            return;
        }

        if(repaint)
        {
            PushStaticToTargets();
        }
    }
}



void OpenRGBMouseSyncPlugin::UpdateStatus(const QString& extra)
{
    if(api_ == nullptr) return;

    QString text;

    if(mouse_index_ < 0)
    {
        text = "Nie znaleziono myszki (szukam po: m914 / ajazz / aj139 / redragon / 25a7).";
    }
    else
    {
        QStringList targets;
        for(size_t i = 0; i < devices_.size(); i++)
        {
            const DeviceInfo& dev = devices_[i];
            if(dev.is_mouse || dev.ctrl == nullptr) continue;
            if(dev.excluded || !dev.usable) continue;
            targets << QString::fromStdString(dev.ctrl->GetName());
        }

        text = QString("Mysz: %1 | urzadzen docelowych: %2%3 | efekt: %4%5")
                   .arg(QString::fromStdString(devices_[mouse_index_].ctrl->GetName()))
                   .arg(targets.size())
                   .arg(targets.isEmpty() ? QString() : QString(" (%1)").arg(targets.join(", ")))
                   .arg(effect_name(active_effect_))
                   .arg(enabled_ ? QString() : QString(" | SYNCHRONIZACJA WYLACZONA"));
    }

    if(!extra.isEmpty()) text += "\n" + extra;

    last_status_ = text;
    if(status_label_ != nullptr) status_label_->setText(text);
}

/*---------------------------------------------------------*\
| Natywny protokol AJAZZ AJ139 PRO (fizyczna mysz)           |
|                                                            |
| Przechwycone z programu AJAZZ (raport feature nr 8, 17 B): |
|  08 03 00 ...                                    "start"   |
|  08 07 00 00 4c 06 <tryb> <55-tryb> <jasn> <55-jasn>       |
|        <predk> <55-predk> 00 00 00 00     tryb/jasn./predk.|
|  (predkosc 1..5 - tylko Breathing; przechwycone ze sterow-  |
|   nika: 01 54, 02 53, 03 52, 04 51, 05 50)                  |
|  08 03 00 ...                                    "start"   |
|  08 07 00 00 2c 04 RR GG BB <55-R-G-B> 00 ...    kolor     |
|  [16] = (0x55 - suma(bajtow 0..15)) & 0xFF                 |
\*---------------------------------------------------------*/
static unsigned char ajazz_checksum(const unsigned char* b)
{
    unsigned int sum = 0;
    for(int i = 0; i < 16; i++) sum += b[i];
    return (unsigned char)((0x55 - sum) & 0xFF);
}

/*---------------------------------------------------------*\
| Nasluch ruchu fizycznej myszki przez Raw Input (WM_INPUT). |
| Dziala takze w grach, ktore przechwytuja kursor (wtedy     |
| GetCursorPos stoi w miejscu i wygladaloby, ze mysz stoi).  |
\*---------------------------------------------------------*/
static std::atomic<ULONGLONG> g_mouse_move_tick{0};

static ULONGLONG ms_mouse_move_tick()
{
    return g_mouse_move_tick.load();
}

static LRESULT CALLBACK ms_mouse_watcher_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if(msg == WM_INPUT)
    {
        RAWINPUT raw;
        UINT     size = sizeof(raw);

        if(GetRawInputData((HRAWINPUT)lp, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1
        && raw.header.dwType == RIM_TYPEMOUSE)
        {
            const RAWMOUSE& m = raw.data.mouse;
            bool moved = false;

            if(m.usFlags & MOUSE_MOVE_ABSOLUTE)
            {
                static LONG px = -1, py = -1;
                LONG x = (LONG)m.lLastX, y = (LONG)m.lLastY;
                if(x != px || y != py)
                {
                    px = x;
                    py = y;
                    moved = true;
                }
            }
            else if(m.lLastX != 0 || m.lLastY != 0)
            {
                moved = true;
            }

            if(moved) g_mouse_move_tick.store(GetTickCount64());
        }
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void ms_mouse_watcher_thread(std::atomic<bool>* stop)
{
    const wchar_t* cls_name = L"OpenRGBMouseSyncRawInput";

    WNDCLASSEXW wc = { 0 };
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = &ms_mouse_watcher_proc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, cls_name, L"", 0, 0, 0, 0, 0,
                                HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if(hwnd != nullptr)
    {
        RAWINPUTDEVICE rid;
        rid.usUsagePage = 0x01; /* Generic Desktop */
        rid.usUsage     = 0x02; /* Mouse */
        rid.dwFlags     = RIDEV_INPUTSINK;
        rid.hwndTarget  = hwnd;
        RegisterRawInputDevices(&rid, 1, sizeof(rid));

        while(!stop->load())
        {
            MSG msg;
            while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Sleep(4);
        }

        DestroyWindow(hwnd);
    }

    UnregisterClassW(cls_name, wc.hInstance);
}

void OpenRGBMouseSyncPlugin::StartMouseWatcher()
{
    if(mouse_watch_running_) return;

    mouse_watch_stop_.store(false);
    mouse_watch_running_ = true;
    mouse_watch_thread_  = std::thread(&ms_mouse_watcher_thread, &mouse_watch_stop_);
}

void OpenRGBMouseSyncPlugin::StopMouseWatcher()
{
    if(!mouse_watch_running_) return;

    mouse_watch_stop_.store(true);
    if(mouse_watch_thread_.joinable()) mouse_watch_thread_.join();
    mouse_watch_running_ = false;
}

bool OpenRGBMouseSyncPlugin::OpenAjazzDevice()
{
    if(ajazz_handle_ != nullptr) return true;

    GUID hid_guid;
    HidD_GetHidGuid(&hid_guid);

    HDEVINFO dev_info = SetupDiGetClassDevs(&hid_guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if(dev_info == INVALID_HANDLE_VALUE) return false;

    bool found = false;
    SP_DEVICE_INTERFACE_DATA ifdata;
    ifdata.cbSize = sizeof(ifdata);

    for(DWORD idx = 0; !found && SetupDiEnumDeviceInterfaces(dev_info, NULL, &hid_guid, idx, &ifdata); idx++)
    {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetail(dev_info, &ifdata, NULL, 0, &needed, NULL);
        if(needed == 0) continue;

        PSP_DEVICE_INTERFACE_DETAIL_DATA detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA)malloc(needed);
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);

        if(SetupDiGetDeviceInterfaceDetail(dev_info, &ifdata, detail, needed, NULL, NULL))
        {
            QString     qpath = QString::fromWCharArray(detail->DevicePath).toLower();
            std::string path  = qpath.toStdString();

            if(path.find("vid_25a7") != std::string::npos
            && path.find("pid_fa7c") != std::string::npos)
            {
                HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

                if(h != INVALID_HANDLE_VALUE)
                {
                    bool ok = false;

                    HIDD_ATTRIBUTES attrs;
                    attrs.Size = sizeof(attrs);
                    if(HidD_GetAttributes(h, &attrs)
                    && attrs.VendorID == 0x25A7 && attrs.ProductID == 0xFA7C)
                    {
                        PHIDP_PREPARSED_DATA pp = NULL;
                        if(HidD_GetPreparsedData(h, &pp))
                        {
                            HIDP_CAPS caps;
                            if(HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS
                            && caps.UsagePage == 0xFF02 && caps.Usage == 2)
                            {
                                ok = true;
                            }
                            HidD_FreePreparsedData(pp);
                        }
                    }

                    if(ok)
                    {
                        ajazz_handle_ = (void*)h;
                        found = true;
                    }
                    else
                    {
                        CloseHandle(h);
                    }
                }
            }
        }
        free(detail);
    }

    SetupDiDestroyDeviceInfoList(dev_info);

    ms_log(QString("AJAZZ: otwarcie urzadzenia (raport 8): %1").arg(found ? "OK" : "NIEUDANE"));
    return found;
}

void OpenRGBMouseSyncPlugin::CloseAjazzDevice()
{
    if(ajazz_handle_ != nullptr)
    {
        CloseHandle((HANDLE)ajazz_handle_);
        ajazz_handle_ = nullptr;
    }
}

void OpenRGBMouseSyncPlugin::SendAjazzPacket(unsigned char* buf)
{
    if(ajazz_handle_ == nullptr && !OpenAjazzDevice()) return;

    buf[16] = ajazz_checksum(buf);

    if(!HidD_SetFeature((HANDLE)ajazz_handle_, buf, 17))
    {
        ms_log("AJAZZ: HidD_SetFeature nie powiodlo sie - zamykam uchwyt");
        CloseAjazzDevice();
    }
}

void OpenRGBMouseSyncPlugin::SendAjazzBegin()
{
    unsigned char b[17] = { 0 };
    b[0] = 0x08;
    b[1] = 0x03;
    SendAjazzPacket(b);
}

void OpenRGBMouseSyncPlugin::ApplyAjazzToMouse()
{
    EnqueueAjazz(active_effect_, master_color_, active_bright_, active_hw_speed_);
}

void OpenRGBMouseSyncPlugin::EnqueueAjazz(int effect, unsigned int color, int brightness, int speed)
{
    /* Nie wysylamy synchronicznie (Sleep 400 ms blokowalby GUI przy kazdej
       zmianie koloru, np. przy animacji z wtyczki Effects). Zapisujemy tylko
       najnowszy stan - watek roboczy wysle go w tle, z throttlingiem. */
    {
        std::lock_guard<std::mutex> lock(ajazz_mutex_);
        ajazz_pending_.valid      = true;
        ajazz_pending_.effect     = effect;
        ajazz_pending_.color      = color;
        ajazz_pending_.brightness = brightness;
        ajazz_pending_.speed      = speed;
    }

    if(!ajazz_worker_running_)
    {
        ajazz_stop_           = false;
        ajazz_worker_running_ = true;
        ajazz_thread_         = std::thread(&OpenRGBMouseSyncPlugin::AjazzWorkerLoop, this);
    }

    ajazz_cv_.notify_one();
}

void OpenRGBMouseSyncPlugin::AjazzWorkerLoop()
{
    for(;;)
    {
        AjazzRequest req;

        {
            std::unique_lock<std::mutex> lock(ajazz_mutex_);

            ajazz_cv_.wait(lock, [this]() { return ajazz_stop_ || ajazz_pending_.valid; });

            if(ajazz_pending_.valid)
            {
                req = ajazz_pending_;
                ajazz_pending_.valid = false;
            }
            else if(ajazz_stop_)
            {
                break;
            }
        }

        if(req.valid)
        {
            SendAjazzState(req.effect, req.color, req.brightness, req.speed);
        }
    }
}

void OpenRGBMouseSyncPlugin::StopAjazzWorker()
{
    if(ajazz_worker_running_)
    {
        {
            std::lock_guard<std::mutex> lock(ajazz_mutex_);
            ajazz_stop_ = true;
        }
        ajazz_cv_.notify_all();

        if(ajazz_thread_.joinable()) ajazz_thread_.join();

        ajazz_worker_running_ = false;
        ajazz_have_last_      = false;
    }
}

void OpenRGBMouseSyncPlugin::SendAjazzState(int effect, unsigned int color, int brightness, int speed)
{
    qint64 now_ms = monotonic_.isValid() ? monotonic_.elapsed() : 0;

    /* wylaczenie */
    if(effect == EFFECT_OFF)
    {
        if(ajazz_have_last_ && ajazz_last_mode_ == 0xFF) return;

        unsigned char b[17] = { 0 };
        b[0] = 0x08; b[1] = 0x07; b[4] = 0x4c; b[5] = 0x02; b[6] = 0x00; b[7] = 0x55;
        SendAjazzBegin();
        Sleep(35);
        SendAjazzPacket(b);

        ajazz_last_mode_ = 0xFF;
        ajazz_have_last_ = true;
        ms_log("AJAZZ: wyslano OFF");
        return;
    }

    if(effect < EFFECT_STATIC || effect > EFFECT_COLORFUL_BREATHING) return;

    /*-----------------------------------------------------*\
    | Fizyczna mysz AJAZZ ma sprzetowo tylko Steady (0x01)  |
    | i Breathing (0x02). Dla pozostalych efektow uzywamy  |
    | Steady, a kolory animacji strumieniujemy (OnAnimFrame).|
    \*-----------------------------------------------------*/
    unsigned char mode = (effect == EFFECT_BREATHING) ? 0x02 : 0x01;

    int br = brightness;
    if(br < 1) br = 1;
    if(br > 10) br = 10;
    unsigned char aj_bright = (unsigned char)(br * 255 / 10);

    /* predkosc: sprzetowo 1..5 (bajt 10 pakietu trybu, bajt 11 = 0x55 - predkosc)
       - przechwycone ze sterownika AJAZZ przy przesuwaniu suwaka Breathing */
    int sp = speed;
    if(sp < 1) sp = 1;
    if(sp > 5) sp = 5;
    unsigned char aj_speed = (unsigned char)sp;

    bool mode_changed       = (!ajazz_have_last_) || (mode != ajazz_last_mode_);
    bool brightness_changed = mode_changed || (aj_bright != ajazz_last_bright_);
    bool speed_changed      = mode_changed || (aj_speed != ajazz_last_speed_);
    bool color_changed      = (!ajazz_have_last_) || (color != ajazz_last_color_);

    /*-----------------------------------------------------*\
    | Strumien kolorow (~5 Hz), ale TYLKO gdy mysz stoi.     |
    |                                                        |
    | Firmware AJAZZ przy kazdym raporcie feature (zmiana   |
    | koloru, trybu) na chwile wstrzymuje raportowanie      |
    | ruchu (kursor sie zacina). Dlatego podczas ruchu      |
    | myszy nie wysylamy nic - wtedy ruch jest calkowicie   |
    | plynny, a kolory animuja, gdy mysz odpoczywa.         |
    |                                                        |
    | Ruch wykrywamy dwojako: przez Raw Input (dziala tez    |
    | w grach z przechwyconym kursorem, gdzie GetCursorPos   |
    | stoi w miejscu) oraz przez GetCursorPos (fallback).   |
    \*-----------------------------------------------------*/
    {
        static POINT  last_pos     = { 0, 0 };
        static bool   pos_valid    = false;
        static qint64 last_move_ms = 0;

        POINT pos = { 0, 0 };
        if(GetCursorPos(&pos))
        {
            if(!pos_valid || pos.x != last_pos.x || pos.y != last_pos.y)
            {
                pos_valid    = true;
                last_pos     = pos;
                last_move_ms = now_ms;
            }
        }

        ULONGLONG raw_tick  = ms_mouse_move_tick();
        bool      raw_moving = (raw_tick != 0) && ((GetTickCount64() - raw_tick) < 400);

        bool user_moving = raw_moving || (pos_valid && (now_ms - last_move_ms) < 400);

        if(ajazz_have_last_ && !mode_changed && !brightness_changed && !speed_changed)
        {
            if(user_moving
            || (ajazz_last_color_send_ms_ != 0 && (now_ms - ajazz_last_color_send_ms_) < 200))
            {
                {
                    std::lock_guard<std::mutex> lock(ajazz_mutex_);
                    if(!ajazz_pending_.valid)
                    {
                        ajazz_pending_.valid      = true;
                        ajazz_pending_.effect     = effect;
                        ajazz_pending_.color      = color;
                        ajazz_pending_.brightness = brightness;
                        ajazz_pending_.speed      = speed;
                    }
                }
                Sleep(user_moving ? 80 : 120);
                return;
            }
        }
    }

    if(mode_changed || brightness_changed || speed_changed)
    {
        unsigned char m[17] = { 0 };
        m[0]  = 0x08;
        m[1]  = 0x07;
        m[4]  = 0x4c;
        m[5]  = 0x06;
        m[6]  = mode;
        m[7]  = (unsigned char)(0x55 - mode);
        m[8]  = aj_bright;
        m[9]  = (unsigned char)(0x55 - aj_bright);
        m[10] = aj_speed;
        m[11] = (unsigned char)(0x55 - aj_speed);

        SendAjazzBegin();
        Sleep(35);
        SendAjazzPacket(m);

        ajazz_last_mode_   = mode;
        ajazz_last_bright_ = aj_bright;
        ajazz_last_speed_  = aj_speed;

        /* firmware AJAZZ potrzebuje czasu po zmianie trybu zanim przyswoi kolor */
        Sleep(mode_changed ? 400 : 35);
    }

    if(mode_changed || brightness_changed || color_changed)
    {
        /* kolor wysylamy PO ustawieniu trybu - tak robi program AJAZZ */
        unsigned char r  = (unsigned char)RGBGetRValue(color);
        unsigned char g  = (unsigned char)RGBGetGValue(color);
        unsigned char bl = (unsigned char)RGBGetBValue(color);

        unsigned char c[17] = { 0 };
        c[0] = 0x08;
        c[1] = 0x07;
        c[4] = 0x2c;
        c[5] = 0x04;
        c[6] = r;
        c[7] = g;
        c[8] = bl;
        c[9] = (unsigned char)((0x55 - r - g - bl) & 0xFF);

        SendAjazzBegin();
        Sleep(20);

        /* przed wyslaniem koloru wez najswiezszy oczekujacy kolor
           (np. kolejna klatka animacji) - mniejsze opoznienie */
        {
            std::lock_guard<std::mutex> lock(ajazz_mutex_);
            if(ajazz_pending_.valid && ajazz_pending_.effect == effect
            && ajazz_pending_.brightness == brightness
            && ajazz_pending_.speed == speed)
            {
                color = ajazz_pending_.color;
                ajazz_pending_.valid = false;

                r  = (unsigned char)RGBGetRValue(color);
                g  = (unsigned char)RGBGetGValue(color);
                bl = (unsigned char)RGBGetBValue(color);
                c[6] = r;
                c[7] = g;
                c[8] = bl;
                c[9] = (unsigned char)((0x55 - r - g - bl) & 0xFF);
            }
        }

        SendAjazzPacket(c);

        ajazz_last_color_         = color;
        ajazz_last_color_send_ms_ = monotonic_.isValid() ? monotonic_.elapsed() : 0;
    }

    ajazz_have_last_ = true;

    /* log z throttlingiem (przy strumieniu kolorow nie zalewamy pliku) */
    if(mode_changed || brightness_changed || speed_changed || (now_ms - ajazz_last_log_ms_) > 1000)
    {
        ajazz_last_log_ms_ = now_ms;
        ms_log(QString("AJAZZ: wyslano tryb=%1 kolor=%2,%3,%4 jasnosc=%5 predkosc=%6")
                   .arg(mode)
                   .arg((int)RGBGetRValue(color)).arg((int)RGBGetGValue(color)).arg((int)RGBGetBValue(color))
                   .arg(aj_bright)
                   .arg(aj_speed));
    }
}

/*---------------------------------------------------------*\
| UI i ustawienia                                            |
\*---------------------------------------------------------*/
QWidget* OpenRGBMouseSyncPlugin::BuildWidget()
{
    QWidget* w = new QWidget();
    QVBoxLayout* layout = new QVBoxLayout(w);

    status_label_ = new QLabel(w);
    status_label_->setWordWrap(true);
    layout->addWidget(status_label_);

    enabled_box_ = new QCheckBox("Synchronizuj podswietlenie z myszka", w);
    enabled_box_->setChecked(enabled_);
    connect(enabled_box_, &QCheckBox::toggled, this, &OpenRGBMouseSyncPlugin::OnEnabledToggled);
    layout->addWidget(enabled_box_);

    twoway_box_ = new QCheckBox("Dwukierunkowo: zmiana koloru na innym urzadzeniu ustawia tez myszke", w);
    twoway_box_->setChecked(twoway_);
    connect(twoway_box_, &QCheckBox::toggled, this, &OpenRGBMouseSyncPlugin::OnTwoWayToggled);
    layout->addWidget(twoway_box_);

    QHBoxLayout* ex_row = new QHBoxLayout();
    ex_row->addWidget(new QLabel("Pomijane urzadzenia (regex):", w));
    exclude_edit_ = new QLineEdit(QString::fromStdString(exclude_pattern_), w);
    connect(exclude_edit_, &QLineEdit::editingFinished, this, &OpenRGBMouseSyncPlugin::OnSettingsEdited);
    ex_row->addWidget(exclude_edit_);
    layout->addLayout(ex_row);

    QHBoxLayout* iv_row = new QHBoxLayout();
    iv_row->addWidget(new QLabel("Sprawdzaj myszke co (ms):", w));
    interval_spin_ = new QSpinBox(w);
    interval_spin_->setRange(250, 5000);
    interval_spin_->setSingleStep(250);
    interval_spin_->setValue(interval_ms_);
    connect(interval_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { OnSettingsEdited(); });
    iv_row->addWidget(interval_spin_);
    iv_row->addStretch(1);
    layout->addLayout(iv_row);

    apply_button_ = new QPushButton("Ustaw teraz kolor myszki na wszystkich", w);
    connect(apply_button_, &QPushButton::clicked, this, &OpenRGBMouseSyncPlugin::OnApplyNowClicked);
    layout->addWidget(apply_button_);

    QLabel* hint = new QLabel(
        "Zmien kolor lub tryb na myszce w OpenRGB - reszta urzadzen sie dostosuje.\n"
        "Zmien kolor na dowolnym innym urzadzeniu - myszka i cala reszta tez sie zmienia.", w);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch(1);

    UpdateStatus();
    return w;
}

void OpenRGBMouseSyncPlugin::OnEnabledToggled(bool checked)
{
    enabled_ = checked;

    if(enabled_box_ != nullptr && enabled_box_->isChecked() != checked)
    {
        QSignalBlocker blocker(enabled_box_);
        enabled_box_->setChecked(checked);
    }
    if(tray_action_ != nullptr && tray_action_->isChecked() != checked)
    {
        QSignalBlocker blocker(tray_action_);
        tray_action_->setChecked(checked);
    }

    if(!checked)
    {
        if(anim_timer_ != nullptr) anim_timer_->stop();
        anim_running_.store(false);
    }
    else
    {
        last_mouse_ = MouseSnapshot();
        need_reapply_ = true;
        streaming_ = false;
        last_mouse_change_ms_ = 0;
        mirror_last_ms_ = 0;
    }

    SaveSettings();
    UpdateStatus();
}

void OpenRGBMouseSyncPlugin::OnTwoWayToggled(bool checked)
{
    twoway_ = checked;
    SaveSettings();
    UpdateStatus();
}

void OpenRGBMouseSyncPlugin::OnSettingsEdited()
{
    if(exclude_edit_ != nullptr) exclude_pattern_ = exclude_edit_->text().toStdString();
    if(interval_spin_ != nullptr)
    {
        interval_ms_ = interval_spin_->value();
        if(tick_timer_ != nullptr) tick_timer_->setInterval(interval_ms_);
    }
    SaveSettings();
    ResolveDevices(true);
}

void OpenRGBMouseSyncPlugin::OnApplyNowClicked()
{
    last_mouse_ = MouseSnapshot();
    need_reapply_ = true;
    Tick();
}

void OpenRGBMouseSyncPlugin::LoadSettings()
{
    enabled_         = true;
    twoway_          = true;
    exclude_pattern_ = "";
    interval_ms_     = 1000;

    if(api_ == nullptr) return;

    try
    {
        nlohmann::json s = api_->GetSettings("MouseSync");
        if(s.is_object())
        {
            if(s.contains("enabled")     && s["enabled"].is_boolean())      enabled_         = s["enabled"].get<bool>();
            if(s.contains("twoway")      && s["twoway"].is_boolean())       twoway_          = s["twoway"].get<bool>();
            if(s.contains("exclude")     && s["exclude"].is_string())       exclude_pattern_ = s["exclude"].get<std::string>();
            if(s.contains("interval_ms") && s["interval_ms"].is_number_integer()) interval_ms_ = s["interval_ms"].get<int>();
        }
    }
    catch(...)
    {
    }

    if(interval_ms_ < 250)  interval_ms_ = 250;
    if(interval_ms_ > 5000) interval_ms_ = 5000;
}

void OpenRGBMouseSyncPlugin::SaveSettings()
{
    if(api_ == nullptr || !loaded_) return;

    try
    {
        nlohmann::json s;
        s["enabled"]     = enabled_;
        s["twoway"]      = twoway_;
        s["exclude"]     = exclude_pattern_;
        s["interval_ms"] = interval_ms_;
        api_->SetSettings("MouseSync", s);
        api_->SaveSettings();
    }
    catch(...)
    {
    }
}

