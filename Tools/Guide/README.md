# Video guide pipeline

The narrated video guide `Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4` (with subtitles in the `.srt` beside it) is made from the real program. It needs no recording software: Windows speaks the narration, Unreal films a scripted tour, and ffmpeg encodes.

1. **Script:** `Tools/Guide/video_script.json` holds, per segment:
   - the narration;
   - how it is filmed (`none`, `still`, `motion`, `timelapse` or `reuse:<segment>`);
   - the overlays drawn on the 1280 × 720 frame: highlighted boxes (optionally one after another) and key badges. Everything else is filmed: since M16 the tour types into the real search box (the optional `type` overlay is no longer used).
2. **Narration:** `powershell -NoProfile -ExecutionPolicy Bypass -File Tools\Guide\make_narration.ps1` uses the Windows speech voice (offline, System.Speech; "Microsoft Zira Desktop" by default). It writes `Saved/VideoGuide/audio/<segment>.wav` and `timing.json`, the length of each segment's narration.
3. **Filming:** `powershell -NoProfile -ExecutionPolicy Bypass -File Tools\test.ps1 -Gallery -Filter RUE.Runtime.VideoTour -ExtraArgs "-RueVideoTour -UseFixedTimeStep -FPS=20 -RenderOffScreen" -TimeoutSeconds 3600`
   - `RUE.Runtime.VideoTour` (`Source/UniverseExplorer/Tests/RueVideoTourTests.cpp`) acts out each segment for as long as its narration lasts and saves every frame to `Saved/VideoGuide/frames/<segment>/`.
   - The fixed time step keeps motion smooth however slowly frames are saved.
   - `-RenderOffScreen` renders without a visible window. Otherwise, minimising the window or locking the remote session stops the drawing, and frames go missing while the tour carries on.
   - The tour starts at the full moon of 2024-04-23, so the landing site is sunlit. It changes settings only in a scratch file.
   - The test fails if a filmed segment is missing frames on disk, if the ship is not flying when J is pressed, or if the landing is not a gentle touchdown (M16).
4. **Composing:** `python -I Tools\Guide\compose_video.py` adds the overlays, the caption band (chapter name and subtitles) and the title and quick-reference cards. It mixes the narration and encodes H.264 + AAC with ffmpeg (on PATH). It refuses to start if a filmed segment's frames have gaps, or if a motion segment is shorter than its narration (M16).
   - It then cuts the animated preview `Docs/Guide/RealisticUniverseExplorer_VideoGuide_preview.gif` from the finished video (clips listed in `PREVIEW`). The repository README shows it, because GitHub plays GIFs inline but not videos.
   - `python -I Tools\Guide\compose_video.py --preview-only` rebuilds just the preview.

After a change to the user interface, run steps 3 and 4 again. After a change to the narration, run all steps. The intermediate files in `Saved/VideoGuide/` (about 3 GB of frames) can be deleted afterwards.
