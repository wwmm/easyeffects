# Changelog
 
## 8.4.0
### 2026-12-31

 
### Features:
- Added the Multiband Limiter effect from Linux Studio Plugins.
- Added a simple PreAmplification effect to adjust gain level.
- Effects in the input/output pipeline list can be renamed using custom labels.
- Effects native windows can be shown even when players are not reproducing or the microphone is not recording audio.
- Exposed level meters for LSP Loudness effect.
- Vertical level meters in various effects UI are now showing the measurement unit.
- Added `delay` control to the Crossfeed effect. It delays the signal sent to the opposite channel to simulate the time sound takes to reach the farther ear.
- Renaming a local preset to a name already in use does not overwrite the other preset anymore.
- Additional controls were added to the autogain plugin.

### Bug fixes:
- The application is not crashing anymore when an autoload preset cannot be parsed.
- The application is not crashing anymore when presets cannot be exported.
- Renaming a local preset now updates the last loaded preset, autoload profiles and fallback preset.
- The Crossfeed `cutoff` control was changing the feed level instead of the cutoff frequency. Presets with a custom cutoff may need retuning.
- The Crossfeed `feed` value was rounded down to a whole decibel, and saved settings were also not applied when the effect started.
- The Convolver level does not change anymore with the sampling rate of the server. Impulse responses with a different rate were too loud or too quiet after resampling.
- The fallback preset does not replace the autoload preset anymore when a device shows up at about the same time as Easy Effects starts.
- When renaming or combining Convolver impulse responses, a number is added if the name is already in use.
- Combining two impulse responses in the Convolver does not damage the result anymore when its samples are larger than 1.0.
- Combining two impulse responses in the Convolver does not leave out the last sample of the first one anymore.
- The Convolver is put in the passthrough mode when settings are reset.
- The application is not crashing anymore when one of the Crystalizer filters cannot be initialized.
- The effects are linked to the output device again as soon as its ports come back after a DSD stream was played directly to it.
- Command line options return a failure exit status when they are given an invalid value or a preset that does not exist, and Easy Effects is already running.

### Other notes:
- Our desktop files for applications menu and autostart service have been updated removing the `StartupNotify` key which caused a little issue on Gnome. If this change causes problems on other desktop environments, let us know in the issue section.

 
## 8.3.3
### 2026-11-21

 
### Features:
- Added new controls introduced in Linux Studio Plugins 1.2.37; `minimum phase filters` (in Stereo/Mid-Side Equalizer and Filter) and `crossover slope` (in Multiband Compressor/Gate).
- Added `hold` and `dry/wet balance` controls in Compressor, Expander, Gate and Multiband Compressor/Gate effects.
- Added `compensate` switchbutton in the Loudness effect.

### Bug fixes:
- Improved the Crystalizer effect fixing the computation of the tap offset from the center of the kernel which was using the unsigned arithmetic.

### Other notes:
- The new changes to filters in the Crystalizer may lead to a perceived slightly difference in the output sound. Expect the effect to sound cleaner but different (likely more subtle at the same intensity settings). Note also that old community presets may be tuned against the buggy behavior.

 
## 8.3.2
### 2026-10-31

 
### Features:

### Bug fixes:
- using an overlay to show notifications in order to avoid layout issues. Putting the inline message inside the main window footer can causes Qt crashes in some cases.

### Other notes:

 
## 8.3.1
### 2026-10-30

 
### Features:
- Added the new DPDFNet model to the Deep Noise Remover effect.
- Added a sample peak meter alongside the true peak meter in the Level Meter effect.
- Added the Harmonizer effect.
- Improved spectrum performance.
- The inactivity timeout has been split into separate settings for the input and output pipelines, which can be enabled and set independently. Existing settings are copied to both.
- The blocklist has been changed to exclude also the applications that have the stream name starting with the word in the list.

### Bug fixes:
- Preset autoload at startup now works also for devices with "Pro Audio" profile.
- In some situations the pipeline was not rebuilt while the global bypass was enabled.

### Other notes:
- HushMic package should be installed in order to use DPDFNet model inside the Deep Noise Remover effect.
- The `rakarrack-plus` package should be installed in order to use the Harmonizer effect.

 
## 8.3.0
### 2026-09-29

 
### Features:
- Now Community Presets using SOFA impulse resposes can be correctly imported to local presets.
- Using the share audio and microphone monitoring features together should be better now.
- More command line options.
- The microphone monitoring volume can be controlled by the user.
- Stepsize for controls in the Pitch effect have been improved.

### Bug fixes:
- Fixed the import feature of the community presets that prevented to save Convolver impulse response and RNNoise models into the local folder. 
- The Community Presets list has been improved to show the preset names and the package names in a different style, which fixed a bug that was hiding the package names in certain cases.

### Other notes:

 
## 8.2.9
### 2026-08-31

 
### Features:
- Duplex devices can now be selected as input/output devices.
- Added a new configuration option that allows the automatic global bypass reset on device change to be disabled.
- A new Mid-Side Equalizer effect based on the LSP Parametric Equalizer x32 MidSide plugin has been added.
- PW_KEY_NODE_LINK_GROUP is now set to the same as PW_KEY_NODE_GROUP. It helps to fix https://github.com/wwmm/easyeffects/issues/4878 

### Bug fixes:
- Some ui buttons "enabled" state was incorrectly bound to the showNativePluginUi key

### Other notes:

 
## 8.2.8
### 2026-07-21

 
### Features:
- A new configuration option that allows Easy Effects virtual devices volume and mute state to be controlled has been added
- A new global shortcut that allows audio sharing to be toggled has been added.
- Our local server has been improved and it is now possible to fully control equalizer parameters through external tools.

### Bug fixes:

### Other notes:

 
## 8.2.7
### 2026-06-29

 
### Features:

### Bug fixes:
- Fixed more inconsistencies in how our desktop file name is reported to desktop environments.

### Other notes:

 
## 8.2.6
### 2026-06-28

 
### Features:

### Bug fixes:
- The StartupWMClass key was removed from our desktop file. It seems to do more harm than good.

### Other notes:

 
## 8.2.5
### 2026-06-27

 
### Features:
- Now instead of building the pipeline immediately we build it after a delay. The application of this delay and its amount can be configured in our preferences window. 
- Improved compatibility with the latest LSP releases
- Improved level meters.
- Updated translations

### Bug fixes:
- The correct StartupWMClass value is used.

### Other notes:

 
## 8.2.4
### 2026-05-23

 
### Features:

### Bug fixes:
- Fixed a regression that caused crashes on systems that set QT_QPA_PLATFORM

### Other notes:

 
## 8.2.3
### 2026-05-23

 
### Features:
- When the microphone is mono we link its port to both the left and right channel ports. It is not the bestway to create stereo from mono. But it should be ok in almost all situations.
- An "Apply Preset" entry was added to the preset entries in our preset dialog.
- The last loaded preset is highlighted in the presets dialog list.
- The location of a few main window controls has been changed.

### Bug fixes:
- The mirophone pipeline was not being relinked after output device changes. This is necessary so that the echo canceller gets uses the correct output device when linking its probes.
- Emit pipelineChanged also when the global bypass is enabled. This makes sure the plugins list displayed in our main window is updated in this situation.

### Other notes:

 
## 8.2.2
### 2026-05-09

 
### Features:
- A new Autotune effect (by x42-plugins) has been added. It can be used to correct the pitch of the input signal in real time.
- The shortcut "Shift + Mouse Wheel" can now be used to change the value of a control in larger steps. Similarly to what is already possible with the page up and down keys.
- Desktop notifications are shown when changing the global bypass state through a global shortcut. For now this only works if the system tray icon is used.
- In order to minimize conflicts with other applications shortcuts our global shortcuts now use the Meta key.
- When effects are disabled a new tray icon that represets this state is used.
- The spectrum frequency range now starts at 1 Hz and ends at 25000 Hz.

### Bug fixes:
- The convolver feature that combines impulse response files was not working. Regression fixed.

### Other notes:
- Package maintainers should include the LV2 module of x42-plugins in order to make the new Autotune effect available.

 
## 8.2.1
### 2026-04-25

 
### Features:
- A new plugin for crosstalk attenuation is available
- Updated translations
- Small QML performance optimizations

### Bug fixes:
- In some distributions like NixOS the speexdsp library is compiled with the fftw backend. So we need to make our speex proecssor plugin to use our global fftw mutex. Otherwise using it together with the convolver or the crystalizer plugin can lead to random crashes.
- The inactivity timeout switch value was not being checked in some cases.

### Other notes:

 
## 8.2.0
### 2026-04-14

 
### Features:

### Bug fixes:
- Fixed a regression in the deep noise remover plugin. When the plugin was restarted its settings were not being reapplied.

### Other notes: 

 
## 8.1.9
### 2026-04-13

 
### Features:
- Small performance improvements to our QML code
- Updated translations

### Bug fixes:
- When running inside Flatpak's sandbox we create Qt's lock and server file in the folder QStandardPaths::TempLocation. This seems to avoid the application not being able to start after a unclean exit.

### Other notes:

 
## 8.1.8
### 2026-03-29

 
### Features:

### Bug fixes:
- Better handling of the occasions where pipewire sends us null port pointers. This should avoid noises in some situations
- Fixed small mistakes in the spectrum frequency axis calculation
- Added a workaround to avoid graphical artifacts when the spectrum is using area mode.

### Other notes:

 
## 8.1.7
### 2026-03-26

 
### Features:
- The ratio control of some plugins can be set with more precision
- The frequency control of some plugins can be set with more precision
- Updated translations

### Bug fixes:
- The default Pre-mix control values of the compressor, gate, expander, multiband compressor and multiband gate were incorrectly set to 0 dB when it should be -Inf. Users will need to manually update their presets in case they do not have set custom pre-mix values.
- We now create Qt's lock file inside QStandardPaths::RuntimeLocation. This should avoid problems with multi user setups.

### Other notes:

 
## 8.1.6
### 2026-03-19

 
### Features:
- Updated translations

### Bug fixes:
- Fixed a regression that made applications like PipeWeaver not work properly together with EasyEffects

### Other notes:

 
## 8.1.5
### 2026-03-17

 
### Features:
- Improved compatibility with PipeWire >= 1.6. Dynamic sampling rate switching should be fully working this time at least in the output effects pipeline.
- Updated translations

### Bug fixes:

### Other notes:

 
## 8.1.4
### 2026-03-11

 
### Features:
- Improved compatibility with PipeWire >= 1.6. Dynamic sampling rate switching should be working again.
- Updated translations

### Bug fixes:

### Other notes:

 
## 8.1.3
### 2026-03-08

 
### Features:
- The bypass state can be retrieved from the command line as we could do with the former GTK version.
- Added a new command line option to toggle the bypass. This could be bound to a custom shortcut key and used on desktop environments that do not support XDG Global Shortcuts protocol.
- The convolver window now allows impulse files to be renamed.

### Bug fixes:
- The tray icon changes done in the last releases were reverted. They caused more problems than solutions.

### Other notes:

 
## 8.1.2
### 2026-02-02

 
### Features:

### Bug fixes:
- Fixed a regression that could cause some plugins to create loud sounds when PipeWire changed latency
- Fixed a random crash caused by use after free in some plugins while they were being removed from the pipeline.

### Other notes:

 
## 8.1.1
### 2026-01-30

 
### Features:
- Added a new plugin that can be used to suppress voice.
- The transition band of the bandpass filters used by the crystalizer plugin can be customized. Higher values will use less CPU. But cause more overlap between the bands.
- The internal state of some plugins are now reset after the inactivity timeout triggers the unlinking of the filters. This should remove the presence of old audio data in the playback when easyeffects resumes operation after a new audio player becomes active.

### Bug fixes:
- Fixed a regression in the crystalizer plugin that caused noises in some situations

### Other notes:

 
## 8.1.0
### 2026-01-16

 
### Features:
- The Crusher plugin by Calf Studio Gear is now available as a new effect for input and output processing pipelines.
- It is now possible to link the output of the output effects pipeline to the input of Easy Effects virtual source device. This allows users to, for example, send the audio being played in their desktops to the people talking to them in a conference room.
- English language can be forced in case the user does not want to translate the labels into the application.
- Repeated names are now automatically handled when importing convolver impulse files.
- The blocklist has a new option that allows the stream media name to be taken into account when blocking streams.
- Added a new option for the Crystalizer effect which gives the ability to set a fixed Pipewire quantum.
- Audio level meters are reset when our pipeline is not linked.

### Bug fixes:
- Easy Effects level meters were clamping the displayed value to zero decibel. Now higher values are correctly shown.
- Noise Reduction effect is not crashing anymore when an invalid model is loaded.

### Other notes:

 
## 8.0.9
### 2025-12-24

 
### Features:
- Our local server was using /tmp as path. What is not the most secure thing to do. It now uses /run/user/user_id.

### Bug fixes:
- The F1 shortcut was broken and was not opening our manual.
- A crash could happen when using multiple convolver or crystalizer instances. As well as using the convolver and the crystalizer in the same pipeline.
- Super long preset names could make the corresponding menu button to not be visible.

### Other notes:

 
## 8.0.8
### 2025-12-12

 
### Features:

### Bug fixes:
- The last crystalizer changes could make EasyEffects crash when PipeWire used the maximum possible latency value. Almost never PipeWire actually does that but it is better to be in the safe side.

### Other notes:

 
## 8.0.7
### 2025-12-12

 
### Features:
- The plugins effects sidebar width can be changed.
- The convolver plugin is now able to load sofa impulse files. It also has a dialog that allows the target orientation to be set.
- Our local server was improved and it is now possible for third party applications to set and get more parameters values.
- Our manual has been converted to mkdocs. And now its available only in online mode.

### Bug fixes:
- RNNoise is supposed to be optional. But that was not actually happening
- In some cases when a preset was removed the most used presets list was not being properly updated.

### Other notes:
- Now that the manual is just an ordinary Github's page the Qt WebEngineView is not used anymore. No need to keep its package as dependency.
- The library libportal-qt6 is only used by the Flatpak package and can be removed from native packages dependencies list.
- Our resampler class is now based on speexdsp resampler. This means libsamplerate can be removed from our packages dependencies.

 
## 8.0.6
### 2025-12-02


### Features:
- Users are now able to set custom colors and other style settings to the spectrum graph.
- Level meter widgets performance has been improved.
- Some of our icons have been replaced by icons from the Freedesktop standard. This way our tray menu should not have missing icons in systems that do not use the icons in Breeze theme.
- Users are now able to select a custom color theme in EasyEffects preferences window.
- Users are now able to set a fps cap to the spectrum and level meters.
- Improved translations.

### Bug fixes:
- The automatic gain control of the Echo Canceller is now registered to the saved presets.

### Other notes:

 
## 8.0.5
### 2025-11-25


### Features:
- The labels of an Equalizer band in the main view are greyed out when the type of the filter is set to "Off", so the user can quickly know which band is enabled or not.
- Added the ability to enable a global excluded apps list. In this mode the blocklist set by the user is always valid and do not depend on the blocklist value set in the loaded preset.
- The tray menu presets list now indicates the last loaded preset if this preset is among the most used ones.
- Performance optimization to some operations that could temporarily freeze the main window animations. Like opening the native window of a heavy plugin.
- Our convolver now supports mono and true stereo impulse response files.

### Bug fixes:
- Fixed a bug that occurred in the import of APO/GraphicEq presets. In certain conditions, when Equalizer Split Channels mode was enabled, the preset imported to a single channel was altering the configuration in the other channel.
- Fixed a bug that caused Easy Effects to sometimes get the wrong default output device.
- Fixed a bug that caused the autoloading window to get the wrong device route when creating a profile.

### Other notes:
- Some of the UI elements that were built with the Overlay Sheets have been ported to use the Kirigami Dialogs. This should help us to better follow KDE HIG. But more work is still needed.

 
## 8.0.4
### 2025-11-20


### Features:

### Bug fixes:
- Fixed a bug that prevented to correctly parse the number in input fields when the unit measurement was not deleted.
- Now the Reset History button in the Deep Noise Remover should work as intended.
- The "end frequency" of enabled bands in the Multiband Compressor are now correctly shown.

### Other notes:
- KDE Breeze theme is a required dependency in Flatpak version. For distribution packages instead we recommend to install the Breeze theme even if it's not strictly required.

 
## 8.0.3
### 2025-11-15


### Features:
- Updated translations

### Bug fixes:
- Fixed a regression introduced by version 8.0.1 that made Easy Effects unable to properly parse extra LV2 paths given by `LV2_PATH`.

### Other notes:

 
## 8.0.2
### 2025-11-15


### Features:
- Improved preset migration function.

### Bug fixes:

### Other notes:

 
## 8.0.1
### 2025-11-14


### Features:
- Added the ability to keep the effects list controls always visible in order to toggle and remove a plugin with a single click.
- Added Flatpak system tray permission handling.
- Added XDG Color Scheme support for the Flatpak version.
- Locale shortcut to quit the service has been changed back to "CTRL+Q".
- Multiple improvements to our user interface that aim to better follow KDE HIG.

### Bug fixes:
- Preset autoloading has been improved to handle more specific hardware which were not detected by the previous system.

### Other notes:
- Since the preset autoloading system has been changed, we recommend the users to reassociate their presets to the preferred input/output audio devices.

 
## 8.0.0
### 2025-11-09


### Features:
- This is our first release using a combination of Qt, QML and Kirigami instead of GTK4. As a result our graphical interface went through major changes.
- Now we have a built-in tray icon and menu. Among other things, the tray menu shows a list of most used input and output presets.
- Our window is now more friendly to small screens. As a result it is friendlier than before to tiling window managers too.
- Easy Effects now remembers the last used plugin or tab and restores them when the window is reopened.
- The previous global bypass button is now exposed as a traditional on/off button.
- Our presets menu became a presets window that now has a third tab dedicated for autoloading profiles.
- It is now possible to set a fallback autoloading profile. If the fallback is enabled, the selected fallback preset is applied for any soundcard or microphone that does not have an autoloading profile.
- The preset autoloading tab shows the current routing of the selected input/output device.
- Presets can be renamed in our presets window.
- Presets backup can be made in our presets window.
- Our spectrum is now drawn by Qt Graphs. For now only Qt color presets are allowed, but this may change in the future.
- We added more local shortcuts, as well as the support for XDG Global Shortcuts protocol. At the moment, if the Wayland compositor correctly implements the protocol, the global effects on/off and the microphone monitor can be toggled when the windows is hidden and Easy Effects is run as background service.
- Dry and wet controls were implemented for the Convolver and Pitch plugins.
- The Pitch plugin now has a button that allows its history to be reset.
- The Crystalizer plugin now has an adaptive intensity mode.
- Our Echo Canceller is now based on the `webrtc` library instead of `speexdsp`. This should improve echo cancellation quality for many users.
- Our manual is now displayed inside our window through WebEngineView. Yelp is not necessary anymore.
- The test signal tab now can generate pink noise.
- We added a configuration option that allows the microphone monitor output to be sent to the output effects pipeline input.
- We added a new Autogain parameter that allows the output level to be forced to zero when the input level is below the silence threshold.
- Improved compatibility with the latest Linux Studio Plugins releases.
- We are now able to show Calf Studio Plugins native window. This requires the `calf` package to be built with its native window.

### Bug fixes:
- We were not locking PipeWire's thread main loop before setting a stream volume and mute controls. This could cause these operations to fail in some situations.

### Other notes:
- Moving to Qt from GTK4 means that a lot has changed about our dependencies. I suggest that package maintainers take a look at our Arch Linux PKGBUILD to see everything that is necessary https://github.com/wwmm/easyeffects/blob/master/PKGBUILD_AUR
- The Crystalizer effect uses the adaptive intensity mode by default. Old presets generated by previous GTK versions should be resaved with adaptive intensity disabled in order to behave the same way as the old mechanism without it.
- For a long time we have been saving presets, impulse responses, rnnoise and autoload profile files in our configuration folder. What is not what XDG standard suggests to be done. Now it's the time to change that. Our master branch now saves these files inside `~/.local/share/easyeffects` and keeps only our database files inside `~/.config/easyeffects`. Easy Effects will copy the current files to the new location and move the old directories to the users trash. This way if something horrible happens the user will be able to get the files back.
- At this moment XDG global shortcuts are working well on KDE. Not so much on GNOME and maybe other desktops too. On Gnome in particular, the shortcut itself does work, but key binding customization seems to be properly implemented only by KDE. Other Wayland implementations should be tested and we invite users to let us know how it works.

 
## 7.2.5
### 2025-07-18


### Features:

### Bug fixes:
- Fixed a bug in the pitch plugin that made the cents and the octaves control to not be reapplied when EasyEffects was restarted

### Other notes:

 
## 7.2.4
### 2025-07-07


### Features:
- The Pitch plugin has new cents and octaves parameters.
- The client-rt.conf is ignored on 1.4.0 or newer PipeWire versions.

### Bug fixes:
- APO export does not crash anymore when an unsupported LSP Equalizer filter is set.
- Fixed a bug in LADSPA wrapper.

### Other notes:

 
## 7.2.3
### 2025-01-06


### Features:
- Improved compatibility with future PipeWire releases. This version will avoid compilation errors like https://github.com/wwmm/easyeffects/issues/3620

### Bug fixes:

### Other notes:

 
## 7.2.2
### 2025-01-05


### Features:
- Updated translations

### Bug fixes:
- Added a workaround for a glibc(or maybe libstdc++) bug that affects locale management. What in turns breaks our spinbuttons on some locales.

### Other notes:

 
## 7.2.1
### 2024-11-22


### Features:

### Bug fixes:
- Fixed a bug that makes the application crash when the option Linux Studio Plugins package is not installed.

### Other notes:

 
## 7.2.0
### 2024-11-20


### Features:
- Updated translations

### Bug fixes:
- Fixed a bug in the crystalizer plugin where the scale values were not being properly applied.

### Other notes:

 
## 7.1.9
### 2024-09-12


### Features:
- Latency compensation can be applied to the spectrum plugin.It will delay its drawing so it matches the latency offset applied by the user on programs like Pavucontrol.

### Bug fixes:
- The command line option that shows EasyEffects version should work properly now.
- Fixed a regression in the autoload preset code.

### Other notes:

 
## 7.1.8
### 2024-08-17


### Features:
- The loudness plugin exposes the ISO 226:2023 standard that is now available in the LSP plugin.
- Updated translations
- Performance optimizations to the spectrum plugin and the LADSPA wrapper

### Bug fixes:
- We were not locking PipeWire's thread main loop before setting a stream volume and mute controls. This could cause these operations to fail in some situations

### Other notes:

 
## 7.1.7
### 2024-06-21


### Features:
- Community Presets have been implemented. Users can install packages containing multiple Easy Effects presets to be imported and applied inside the application. These packages will be maintained and shipped by volunteers. You can search them on the repositories of your favorite distribution.
- Added the ability of collapsing the sidebar to hide the effects list and expand the area of the effects user interface.
- EasyEffects won't touch streams that define `PW_KEY_TARGET_OBJECT` to an output device that is different from the one EasyEffects is using.
- Equalizer APO import feature can now apply Band-Pass filters.

### Bug fixes:
- A change in GTK 4.14.1 prevented to apply the values inserted into the text field of our SpinButton widgets. This issue is now resolved.
- The latest Maximizer plugin releases do not have the ceiling control anymore. So we removed it from our user interface (you can use the plugin input gain to retrieve the same functionality).
- Equalizer APO import feature does not crash anymore on Flatpak when invalid values are provided.

### Other notes:
- In order for Community Presets to be correctly shipped, packagers are invited to read and follow the guidelines linked inside the README of EasyEffects master branch.
- Presets with Convolver and/or Noise Reduction (RNNoise) effects created before `7.2.0` version are deprecated. Please reload the irs/model file inside the Convolver/RNNoise UI and resave the preset.

 
## 7.1.6
### 2024-03-29


### Features:
- Improved the pipeline management system. Non-limiter effects are placed before the limiter even if the last two plugins in the pipeline are a limiter followed by a level meter.

### Bug fixes:
- Fixed a regression that prevented the level meters to be updated under certain conditions.

### Other notes:

 
## 7.1.5
### 2024-03-22


### Features:
- We now set `monitor.passthrough = true` in our virtual devices. This will allow latency offset to be properly applied by video players when PipeWire > 1.0.3 is released.
- Updated translations.

### Bug fixes:

### Other notes:

 
## 7.1.4
### 2024-02-01


### Features:
- EasyEffects will try to avoid moving to its virtual sources streams for which the user has set a custom `target.object` that is different from the mic EE is recording from. The stream has to be started when EE is already running for this logic to take effect.
- Updated translations
- The equalizer can export basic APO preset files
- Our players/recorders tab will show the audio client binary name in the cases were no app name is defined.
- EasyEffects version can be shown in the command line through the option `--version`

### Bug fixes:
- A workaround for a bug in gtk4 GtkLevelBar was implemented and will be kept in place until GTK developers fix things on their side

### Other notes:

 
## 7.1.3
### 2023-11-08


### Features:
- Updated translations

### Bug fixes:
- Fixed a regression introduced in `7.1.2` that could cause EasyEffects to crash

### Other notes:

 
## 7.1.2
### 2023-11-08


### Features:
- Updated translations

### Bug fixes:
- The DeepFilterNet plugin can now be added to the preset file

### Other notes:

 
## 7.1.1
### 2023-10-27


### Features:
- The spectrum has a new option that allows the dynamic vertical scale to be disabled.
- Improved compatibility with the latest LSP releases.

### Bug fixes:
- Fixed an incorrect drawing of the impulse response file characteristics

### Other notes:

 
## 7.1.0
### 2023-09-07


### Features:

### Bug fixes:
- Fixed a small bug the prevented the noise reduction voice activity threshold from being properly initialized.

### Other notes:

 
## 7.0.9
### 2023-09-07


### Features:
- Added a new control to the noise reduction plugin that allows the voice detection to be disabled.

### Bug fixes:

### Other notes:

 
## 7.0.8
### 2023-08-29


### Features:
- The Filter effect has been improved with new parameters since it has been ported from Calf Studio to Linux Studio Plugins.
- Noise reduction by RNNoise has been improved with the addition of Release and VAD Threshold controls.
- Noise reduction by RNNoise can now mix the original and denoised signals to avoid the output to sound too "dry".

### Bug fixes:

### Other notes:
- This release is intended to work with versions of Linux Studio Plugins equal or greater than "1.2.10".
- EasyEffects is now buildable also with libc++.

 
## 7.0.7
### 2023-08-11


### Features:
- The Expander from Linux Studio Plugins can be used in Easy Effects.
- The Equalizer bands now have an additional gain control that allows for more efficient input of values that are hard to set in the scale. More details at https://github.com/wwmm/easyeffects/issues/1383.
- Added the ability to select and load multiple files in the opening dialogs for presets, Convolver impulse responses and RNNoise models.

### Bug fixes:
- Fixed the Solo button in the Equalizer band settings.

### Other notes:
- Easy Effects folders under `/etc` have been deprecated and presets located there won't be loaded anymore. At the moment only local presets under `~/.config/easyeffects` are automatically loaded in the Presets Menu. In the future we will implement a new system to install, manage and import Community Presets.

 
## 7.0.6
### 2023-07-28


### Features:
- An "Experimental Features" section was added to our preferences window.
- The native window of the LSP plugins can be used. This is an experimental feature intended only for advanced users. So expect some bugs.
- Fractional semitone values can now be used in the Pitch Shift effect.

### Bug fixes:
- The input/output device dropdown in our PipeWire tab is updated when the system default device changes and `Use Default` is enabled. This fixes issue https://github.com/wwmm/easyeffects/issues/1989.

### Other notes:

 
## 7.0.5
### 2023-06-11


### Features:
- A new `Level Meter` plugin based on `libebur128` has been added.
- The Pitch plugin now uses the library SoundTouch instead of Rubberband. Hopefully some of the mysterious crashes that were happening with Rubberband are not going to happen anymore.
- Improved compatibility with recent PipeWire versions. More information at https://gitlab.freedesktop.org/pipewire/pipewire/-/issues/3196

### Bug fixes:
- Active Equalizer filters are not set to `Bell` type anymore when the number of bands changes.

### Other notes:
- Rubberband is not a dependency anymore since it has been replaced by SoundTouch.

 
## 7.0.4
### 2023-05-01


### Features:
- The presets menu now asks for confirmation before saving/deleting a preset file.

### Bug fixes:
- The plugin reset should not make its controls innefective anymore.

### Other notes:
- Speex is no longer incorrectly listed as a build dependency (speexdsp is still a build dependency)
- RNNoise is no longer an autodependency. It is now required by default, if not available it must be explicitly disabled with -Denable-rnnoise=false

 
## 7.0.3
### 2023-04-06


### Features:
- Updated translations.

### Bug fixes:
- A small mistake was done in the last release. Making a new one to make sure people have the right branch in the package

 
## 7.0.2
### 2023-04-06


### Features:
- The Equalizer "sort bands" feature is now ordering bands on GSettings, so the result can be saved into presets.
- Improved performance when resetting keys.

### Bug fixes:
- Fixed the "Large Empty Hall" preset selection in the Reverberation effect.
- Fixed some misuses of PipeWire's API that can potentially fix some random bugs some users are facing.

### Other notes:
- As we are removing code deprecated by `GTK 4.10` the minimum GTK version has been increased.

 
## 7.0.1
### 2023-02-26


### Features:
- The spectrum plugin update rate was improved. Different sampling rates should lead to similar update frequencies visually.
- The update interval used by level meters and the spectrum can be customized by the user.
- The equalizer band gain slider value can be updated in larger steps. Fine grain control is still possible through the keyboard up/down keys.
- Small improvements to the echo canceller.

### Bug fixes:
- The echo canceller probes were not being linked to the soundcard after the move to multiple filters instances. This should be fixed now.


 
## 7.0.0
### 2022-11-02


### Features:
- It is now possible to add more than one filter instance to the effects pipeline.
- A new `Speech Processor` plugin based on the Speex library was added. Besides providing noise suppression it also can detect voice activity. It is a decent alternative to the cases where the rnnoise library does not work well.
- Improved compatibility with Linux Studio Plugins `1.2.3`.
- GraphicEQ presets can be imported into the Equalizer effect.
- The application name has been changed to `Easy Effects` to adhere to the naming conventions of GNOME Human Interface Guidelines.
- The documentation has been updated.
- Improved presets autoloading.
- The Autogain silence threshold can now be configured by the user.
- Dry and wet controls added to the Stereo Tools effect.
- The echo canceller now has a residual noise suppression control also based on the Speex library.

### Bug fixes:
- When the mouse was hovering over a chart the wrong value for the x axis coordinate was being shown. This regression is fixed.

### Other notes:
- Because of the new multiple instances feature, the preset format has changed, but the old one is still compatible to be loaded. Anyway take in consideration that saving the current preset will always write it in the new format.

 
## 6.3.0
### 2022-09-02


### Features:
- Multiband Gate implementation has been migrated from CALF to Linux Studio Plugins.
- The preset autoloading code compatibility with bluez5 devices has been improved.
- Wet/dry controls were added for some plugins
- Effect interface is no longer loaded when the related lv2 plugin is not installed on the system. In its place a status message to the user is shown.
- The documentation has been updated
- Improved debug messages
- Updated translations

### Bug fixes:

### Other notes:

 
## 6.2.8
### 2022-07-25


### Features:
- Improved translations

### Bug fixes:
- Fixed a bug where EasyEffects could crash when closing its window while effects were being applied.

### Other notes:

 
## 6.2.7
### 2022-07-18


### Features:
- The bypass state can be saved to the preset file. The reasons why this was done can be seen at https://github.com/wwmm/easyeffects/issues/1039
- The preset autoloading code compatibility with usb devices has been improved.
- A dialog is shown to the user when a preset fails to load or a preset/impulse file fails to be imported.
- The SideChain Gate plugin from `Linux Studio Plugins` is now used instead of the one from Calf Studio.

### Bug fixes:
- EasyEffects should not crash anymore when the user locale is not properly configured.
- A workaround was implemented in our icon to deal with the lack of proper SVG support in QT.

### Other notes:

 
## 6.2.6
### 2022-06-22


### Features:
- When effects are disable to an application we now set its target metadata to null. This will allow the media session
 manager (wireplumber) to properly move the stream to a new device.
- A new configuration option was added. It allows EasyEffects to ignore streams whose purpose is to monitor sink
 devices. This will help to fix some of problems our users were having when using OBS.
- The code that shows the stream sample format has been improved
- The rnnoise library is now optional. This should help package maintainers to build
 a Debian package. See https://github.com/wwmm/easyeffects/issues/1000 for more information.
- Our logs now show the source code line where the messages are being printed
### Bug fixes:
- The "enable effects" checkbox in our window was not being updated when third party programs like pavucontrol
 moved the stream away from our virtual devices. This should be fixed now.
- Fixed a crash that could happen when the maximum autogain history was changed.
- Avoid crashes when pw-mididump is running

 
## 6.2.5
### 2022-04-30


### Features:
- The interface of the pitch plugin was improved
- Our application icon is now compatible with desktops that uses QT
- Our blocklist code will use the `application.id` tag if the stream sets it
- In order to avoid problems with the mouse scroll the entries in the applications list shown in our `Players/Recorders` tab do not show a volume scale anymore. More details about the problem and the solution for it can be found on https://github.com/wwmm/easyeffects/issues/1211 and https://github.com/wwmm/easyeffects/issues/1427
- When no application is available for display in the `Players/Recorders` a message will be shown to the user
- Many translation updates
### Bug fixes:
- Fixed a bug where EasyEffects crashed when the number of points displayed in the spectrum was changed while our pipeline was active and the spectrum widget was visible
- The pipeline latency value displayed in our window could be wrong in some situations. This was fixed.

 
## 6.2.4
### 2022-03-07


### Features:
- There is a new setting allowing the user to select an inactivity timeout for the pipeline. When no client is playing to or recording from our devices the filters will be unlinked after the timeout is reached. This is done to make sure we do not waste CPU power processing silence.
- The autogain plugin now allows the user to select which of the three loudness are used to calculate the geometric mean.
- The autogain plugin now allows the maximum history to be set and does not use `libebur128` histogram mode anymore. This should avoid the cases where the `Integrated` loudness gets stuck forever in the same value.
- EasyEffects icon has been updated in a way that should make it visible in QT desktops.
### Bug fixes:
- The command line option that returns the global bypass state is working again.

 
## 6.2.3
### 2022-01-29


### Features:
- The crossfeed filter should deal better with PipeWire's dynamic latency switches. Jumps in volume level should not happen anymore in these situations.

### Bug fixes:

- Fixed a bug that prevented mono microphones from properly working with EasyEffects

 
## 6.2.2
### 2022-01-27


### Features:
- Support for the next PipeWire release `0.3.44`
- The autogain filter should deal better with PipeWire's dynamic latency switches. Jumps in volume level should not happen anymore in these situations.
- We added an option that allows the volume and mute state of our virtual devices to be reset when EasyEffects starts. It should help with the cases were our devices are muted by the audio server for unknown reasons.
- Better support for computer suspending.
- Updated translations

### Bug fixes:

- Fixed a bug where trying to create an autoloading profile without having presets caused the application to crash.

 
## 6.2.1
### 2022-01-05


### Bug fixes:
- Fixed a bug where setting a equalizer band `quality` to `zero` would lead to an application crash.

 
## 6.2.0
### 2022-01-04


### Features:
- LibAdwaita is used to create some parts of our window and for handling the switching between dark and light themes.
- The settings menu has been redesigned using LibAdwaita widgets.
- Equalizer APO preset import feature has been improved to apply not only the Bell filter, but also other supported ones (at the moment only the Bandpass filter is not available in LSP plugin).
- The `Reset All Settings` function in our menu should work in Flatpak now.
- We have a new option that allows the user to disable our menus `autohide`. This may help to workaround some bugs Popover menus currently have on gtk4.

### Bug fixes:

- More robust parsing to import APO presets saved with comma as thousands separator in central frequency band.

### Other notes:

- The fmt library is a new dependency https://github.com/fmtlib/fmt. At least while the c++ compilers do not implement its features. This is expected to happen in the next years.
- GTKMM and GLIBMM are not a dependency anymore. We now use gtk4 directly.

 
## 6.1.5
### 2021-11-17


### Features:
- It is now possible to combine impulse responses in the Convolver interface. A new impulse file is generated and it should be visible in the impulse list.
- Improved `x axis` drawings in our plots. Now the number of labels is adjusted dynamically depending on our window width.
- The documentation has been updated reflecting the new EasyEffects features. Old references about PulseEffects have been removed. The documentation button has been added in the menu section.

### Bug fixes:

- When a spinbutton is filled with an out of range value, now it is updated with the lowest/highest value rather than resetting to the previous one.
- The application window now remembers the maximized state and restores it on the next opening event.

### Other notes:

- The `tbb` library is a new dependency https://www.threadingbuildingblocks.org

 
## 6.1.4
### 2021-10-16


### Features:
- The Limiter and the Multiband Compressor plugins can now use an optional external sidechain.
- The Autogain plugin now allows the user to select which Loudness is used as reference for the volume correction.
- The APO Profile Import feature of Equalizer plugin now parses the "Pre Amplification" parameter.
- Optional Cubic Volume can be enabled in General Settings.

### Bug fixes:

- The Spectrum plugin was supposed to enter passthrough whenever it was not visible, but this was happening only when our window was closed.
- Improved support for Assistive Technology.
- The probes used in some filters like the Compressor and the Limiter were not being relinked after changing the order of the plugins in the pipeline. It should be working now.

 
## 6.1.3
### 2021-10-03


### Features:
- PipeWire monitor streams are now excluded and removed from the applications list.

### Bug fixes:

- Hopefully crashes like the one reported at https://github.com/wwmm/easyeffects/issues/1172 are fixed.
- Prevented a case in which Spectrum was crashing.
- Pavucontrol is not added anymore to input applications list on systems with localization different than English.

 
## 6.1.2
### 2021-09-20


### Features:
- Improved compatibility with WirePlumber. This is needed to run on systems that decided to use it instead of the built-in PipeWire session manager. More information at https://github.com/wwmm/easyeffects/issues/1144.

 
## 6.1.1
### 2021-09-17


### Features:
- When trying to add an autoloading profile for a device already in the list its target preset will be updated. This way we can change the profile preset without having to remove and recreating it.
- The preset autoloading support implementation was redesigned again. It should work on more hardware now. For more information see https://github.com/wwmm/easyeffects/issues/1051.
- If the Limiter or the Maximizer are set in the last position of the plugin stack, new plugins are added at the second to last position in order to prevent hardware damage on eventually high output level.
- Removing an application from the blocklist, its previous enabled state is restored.

### Bug fixes:

- Sometimes when removing imported models from the noise reduction plugin the current used model was not properly updated. This should be fixed now.
- When editing presets files in an external editor, duplicated entries won't be shown in our presets menu.
- Now the blocklist is correctly set when switching presets.
- Now the status of the global bypass button is correctly updated when changing plugin stack.
- Missing icons on the system should not be shown inside the application info UI (if an application icon could not be shown even if you're sure it's correctly installed, please open an issue).
- Some icons not showing in Plasma DE with Breeze icon theme should appear now.

 
## 6.1.0
### 2021-08-17


### Features:
- Updated Chinese translation.
- Updated Italian translation.
- Added support for the compressor parameter `Boost Amount`
- The multiband compressor plugin now uses the stereo multiband compressor plugin from Linux Studio Plugins instead of the one from Calf Studio.
- The limiter plugin now uses the stereo limiter plugin from Linux Studio Plugins instead of the one from Calf Studio.
- LV2 filters now are spawned in PipeWire graph only when loaded the first time. Once loaded, they remain connected until EasyEffects shutdown.

### Bug fixes:

- The echo canceller sampling rate is now properly set.
- The threshold parameter from the deesser plugin is now saved to the preset file.
- Improved band splitting for crystalizer with new default intensity values.
- Depending on the input gain or output gain values the corresponding level bars could not be aligned.
- When adding more equalizer bands they are set to `Bell` instead of `Off`.
- Equalizer APO presets loading is now working properly on locales different than C.
- Improved linking management between port filter nodes in PipeWire.
- The crystalizer plugin signal amplification was too high before. It should be within more reasonable levels now.

 
## 6.0.3
### 2021-07-16


### Features:
- Improved the resampler used in the plugins that require one(like the rnnoise plugin)
- Updated translations

### Bug fixes:

- Setting multiple autoloading presets should be fine now
- Transient windows are now properly set for some plugins dialogs
- The convolver impulse response menu was improved to workaround an issue where the impulse files was not loaded when only one was available in the menu, see https://github.com/wwmm/easyeffects/issues/1011
- Fixed a bug that could make the pitch plugin to not be properly initialized
- The saturation warning should not displace its neighbor widgets anymore
- Fixed the locale in a few widgets
- Fixed wrong alignment in a few widgets

 
## 6.0.2
### 2021-07-11


### Features:
- The Loudness plugin is being used again for the reasons described at https://github.com/wwmm/easyeffects/issues/820. This means that http://drobilla.net/plugins/mda/Loudness is an optional dependency again.

### Bug fixes:

- Fixed a segmentation fault that happened when optional dependencies were not installed

 
## 6.0.1
### 2021-07-09


### Features:
- Improved equalizer interface.
- Now we use a sidechain LSP compressor that allows the user to select and external source as the sidechain input.
- We now support the LSP compressor `Boosting` mode.
- When `split-channels` is enabled in the equalizer the imported APO preset will be applied only to the channel being visualized in the window. This will allow to import different presets for each channel instead of just settings the same values to both.

### Bug fixes:

- Fixed some segmentation faults that could happen when creating a preset autoloading profile or removing presets

 
## 6.0.0
### 2021-07-07


### Features:
- This is one of the biggest releases that I have ever made. The amount of changes is so big that it is hard to talk about everything here.
- The following are just the most import ones. People interested on the journey that got us here can take a look at https://github.com/wwmm/easyeffects/issues/904 and https://github.com/wwmm/easyeffects/issues/874.
- The application and its repository have been renamed from PulseEffects to `EasyEffects`
- gtkmm3 was replaced by gtkmm4
- Gstreamer was replaced by native PipeWire filters.
- Many features were reimplemented from scratch. The preset autoloading is one example. Another remarkable change will be seen in the plugins selection menu. Now the user can show in the window only the plugins that he/she wants to use.
- Boost is no longer a dependency. The price paid for that was a little change in our presets structures. With some patience it is possible to edit PulseEffects presets in a text editor and make them work in EasyEffects. Hopefully someone will come up with a script for this in the feature.
- New libraries are being used and some of the librarires that were optional before are now required
