import 'dart:math' as math;

import 'package:flutter/material.dart';

import 'native/engine_renderer_bindings.dart';
import 'native/engine_renderer_view.dart';
import 'ui/camera_controls.dart';
import 'ui/engine_controls.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  EngineRendererBindings.instance.loadIfNeeded();
  runApp(const MainApp());
}

class MainApp extends StatelessWidget {
  const MainApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'CylinderWorks',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        colorScheme: ColorScheme.fromSeed(
          seedColor: const Color(0xff61b4ff),
          brightness: Brightness.dark,
          surface: const Color(0xff131b24),
        ),
        scaffoldBackgroundColor: const Color(0xff080d13),
        dividerColor: Colors.white12,
        sliderTheme: const SliderThemeData(trackHeight: 4),
      ),
      home: const EngineRendererScreen(),
    );
  }
}

class EngineRendererScreen extends StatefulWidget {
  const EngineRendererScreen({super.key});

  @override
  State<EngineRendererScreen> createState() => _EngineRendererScreenState();
}

class _EngineRendererScreenState extends State<EngineRendererScreen> {
  bool _expanded = false;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      body: SafeArea(
        child: LayoutBuilder(
          builder: (context, constraints) {
            final width = constraints.maxWidth;
            final height = constraints.maxHeight;
            final docked = width < 540 || (width < 760 && height > width);
            final compact = width < 1000 || height < 580;
            final margin = compact ? 8.0 : 16.0;
            final rail = docked ? 0.0 : (width * .42).clamp(264.0, 394.0);
            final dock = !docked
                ? 0.0
                : _expanded
                ? height * .68
                : math.min(384.0, height * .45);
            final left = docked ? 0.0 : rail + 2 * margin;

            // Keep the platform view mounted through rotation and give the native
            // camera exactly the visible viewport, never the area under the dock.
            return Stack(
              children: [
                Positioned.fill(
                  left: left,
                  bottom: dock,
                  child: const EngineRendererView(),
                ),
                Positioned(
                  left: docked ? 0 : margin,
                  bottom: docked ? 0 : margin,
                  width: docked ? width : rail,
                  height: docked ? dock : math.max(0, height - 2 * margin),
                  child: EngineControlsPanel(
                    compact: docked,
                    expanded: _expanded,
                    onToggleSize: docked
                        ? () => setState(() => _expanded = !_expanded)
                        : null,
                  ),
                ),
                Positioned(
                  top: margin,
                  left: left + margin,
                  right: margin + 48,
                  child: const IgnorePointer(
                    child: Align(
                      alignment: Alignment.centerLeft,
                      child: DecoratedBox(
                        decoration: BoxDecoration(
                          color: Color(0xb3080d13),
                          borderRadius: BorderRadius.all(Radius.circular(8)),
                        ),
                        child: Padding(
                          padding: EdgeInsets.symmetric(horizontal: 10, vertical: 7),
                          child: Text(
                            'CylinderWorks',
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: TextStyle(fontWeight: FontWeight.w700),
                          ),
                        ),
                      ),
                    ),
                  ),
                ),
                Positioned(
                  right: margin,
                  bottom: dock + margin,
                  child: ConstrainedBox(
                    constraints: BoxConstraints(
                      maxHeight: math.max(0, height - dock - 2 * margin),
                    ),
                    child: SingleChildScrollView(
                      primary: false,
                      child: CameraControls(compact: compact),
                    ),
                  ),
                ),
              ],
            );
          },
        ),
      ),
    );
  }
}
