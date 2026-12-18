/*---------------------------------------------------------*\
| OpenRGBMouseSyncPlugin.h                                  |
|                                                           |
|  Dwukierunkowa synchronizacja podswietlenia OpenRGB       |
|  z myszka (AJAZZ AJ139 PRO / Redragon M914 NIX).          |
\*---------------------------------------------------------*/
#pragma once

#include <QObject>
#include <QTimer>
#include <QElapsedTimer>
#include <QWidget>
#include <QAction>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "OpenRGBPluginInterface.h"

class OpenRGBMouseSyncPlugin : public QObject, public OpenRGBPluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID FILE "OpenRGBMouseSyncPlugin.json")
    Q_INTERFACES(OpenRGBPluginInterface)

public:
    OpenRGBMouseSyncPlugin();
    ~OpenRGBMouseSyncPlugin();

    /*-----------------------------------------------------*\
    | OpenRGBPluginInterface                                |
    \*-----------------------------------------------------*/
    OpenRGBPluginInfo   GetPluginInfo() override;
    unsigned int        GetPluginAPIVersion() override;
    void                Load(OpenRGBPluginAPIInterface* plugin_api_ptr) override;
    QWidget*            GetWidget() override;
    QMenu*              GetTrayMenu() override;
    void                Unload() override;
    void                OnProfileAboutToLoad() override;
    void                OnProfileLoad(nlohmann::json profile_data) override;
    nlohmann::json      OnProfileSave() override;
    unsigned char*      OnSDKCommand(unsigned int pkt_id, unsigned char* pkt_data, unsigned int* pkt_size) override;
    void                ProfileManagerUpdated(unsigned int update_reason) override;
    void                ResourceManagerUpdated(unsigned int update_reason) override;
    void                SettingsManagerUpdated(unsigned int update_reason) override;

    /* callback kontrolera (moze przyjsc z innego watku) */
    static void         ControllerUpdateCallback(void* arg, unsigned int update_reason, void* controller);

private slots:
    void OnTick();
    void OnAnimFrame();
    void OnEnabledToggled(bool checked);
    void OnTwoWayToggled(bool checked);
    void OnSettingsEdited();
    void OnApplyNowClicked();

private:
    struct DeviceInfo
    {
        RGBControllerInterface* ctrl               = nullptr;
        bool                    is_mouse           = false;
        bool                    excluded           = false;
        bool                    usable             = false;
        unsigned int            pushed_color       = 0;
        bool                    has_pushed         = false;
        bool                    external           = false; /* ktos inny (np. Aurora) animuje to urzadzenie */
        qint64                  external_until_ms  = 0;
        unsigned int            candidate_color    = 0;
        qint64                  candidate_since_ms = 0;
        /* sledzenie zmian koloru (wykrywanie animacji np. z wtyczki Effects) */
        bool                    color_valid        = false;
        bool                    color_streaming    = false;
        qint64                  last_color_ms      = 0;
        unsigned int            last_color_seen    = 0;
    };

    struct MouseSnapshot
    {
        bool         valid      = false;
        int          mode_idx   = -1;
        std::string  mode_name;
        unsigned int color      = 0;
        int          speed      = 5;   /* znormalizowana 1..10 (do animacji programowych) */
        int          hw_speed   = 5;   /* sprzetowa 1..5 (bajt predkosci pakietu AJAZZ)     */
        int          brightness = 10;
    };

    /* urzadzenia */
    void ResolveDevices(bool force);
    void RegisterCallbacks();
    void UnregisterCallbacks();
    bool EnsurePerLed(RGBControllerInterface* ctrl);
    MouseSnapshot ReadMouse(DeviceInfo& info);

    /* synchronizacja */
    void Tick();
    void ApplyMouseToTargets(bool animated_frame);
    void PushStaticToTargets();
    void SetMouseStatic(unsigned int color);
    void UpdateStatus(const QString& extra = QString());

    /* UI / ustawienia */
    QWidget* BuildWidget();
    void LoadSettings();
    void SaveSettings();

    /* natywny protokol AJAZZ (fizyczna mysz) - wysylka w osobnym watku */
    struct AjazzRequest
    {
        bool         valid      = false;
        int          effect     = 0;
        unsigned int color      = 0;
        int          brightness = 10;
        int          speed      = 5;   /* sprzetowa 1..5 (bajt predkosci pakietu AJAZZ) */
    };
    void    ApplyAjazzToMouse();
    void    EnqueueAjazz(int effect, unsigned int color, int brightness, int speed);
    void    AjazzWorkerLoop();
    void    SendAjazzState(int effect, unsigned int color, int brightness, int speed);
    void    StopAjazzWorker();
    bool    OpenAjazzDevice();
    void    CloseAjazzDevice();
    void    SendAjazzPacket(unsigned char* buf);
    void    SendAjazzBegin();
    void*   ajazz_handle_ = nullptr;

    /* nasluch ruchu fizycznej myszki przez Raw Input - dziala takze w grach,
       ktore przechwytuja kursor (GetCursorPos stoi wtedy w miejscu) */
    void    StartMouseWatcher();
    void    StopMouseWatcher();
    std::thread                 mouse_watch_thread_;
    std::atomic<bool>           mouse_watch_stop_{false};
    bool                        mouse_watch_running_ = false;

    std::thread                 ajazz_thread_;
    std::mutex                  ajazz_mutex_;
    std::condition_variable     ajazz_cv_;
    AjazzRequest                ajazz_pending_;
    bool                        ajazz_stop_          = false;
    bool                        ajazz_worker_running_ = false;
    unsigned char               ajazz_last_mode_          = 0;
    int                         ajazz_last_bright_        = -1;
    int                         ajazz_last_speed_         = -1;
    unsigned int                ajazz_last_color_         = 0;
    bool                        ajazz_have_last_          = false;
    qint64                      ajazz_last_log_ms_        = 0;
    qint64                      ajazz_last_color_send_ms_ = 0;

    /* wykrywanie strumienia kolorow (np. wtyczka Effects / animacja) */
    qint64                      last_mouse_change_ms_ = 0;
    qint64                      stream_last_ms_       = 0;
    bool                        streaming_            = false;

    /* lustrzenie animacji z innych urzadzen na mysz (np. wtyczka Effects,
       ktora nie obejmuje myszy) */
    qint64                      mirror_last_ms_       = 0;

    /* API i stan */
    OpenRGBPluginAPIInterface*  api_            = nullptr;
    bool                        loaded_         = false;

    QWidget*                    widget_         = nullptr;
    QLabel*                     status_label_   = nullptr;
    QCheckBox*                  enabled_box_    = nullptr;
    QCheckBox*                  twoway_box_     = nullptr;
    QLineEdit*                  exclude_edit_   = nullptr;
    QSpinBox*                   interval_spin_  = nullptr;
    QPushButton*                apply_button_   = nullptr;
    QMenu*                      tray_menu_      = nullptr;
    QAction*                    tray_action_    = nullptr;

    QTimer*                     tick_timer_     = nullptr;
    QTimer*                     anim_timer_     = nullptr;
    QElapsedTimer               anim_clock_;
    QElapsedTimer               monotonic_;

    std::atomic<bool>           eval_queued_{false};
    std::atomic<bool>           anim_running_{false};

    std::vector<DeviceInfo>     devices_;
    std::vector<void*>          registered_controllers_;
    int                         mouse_index_    = -1;

    MouseSnapshot               last_mouse_;
    unsigned int                master_color_   = 0x0000FF; /* czerwony w formacie RGBColor */
    int                         active_effect_  = 0;
    int                         active_speed_   = 5;
    int                         active_hw_speed_ = 5;
    int                         active_bright_  = 10;
    bool                        need_reapply_   = true;
    double                      anim_start_sec_ = 0.0;

    bool                        enabled_        = true;
    bool                        twoway_         = true;
    std::string                 exclude_pattern_;
    int                         interval_ms_    = 1000;

    QString                     last_status_;
};
