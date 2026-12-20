import 'package:flutter/material.dart';

import 'native/engine_renderer_bindings.dart';
import 'native/engine_renderer_view.dart';
import 'ui/camera_controls.dart';
import 'ui/engine_controls.dart';
import 'ui/monitoring_overlay.dart';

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
      theme: ThemeData.dark().copyWith(
        scaffoldBackgroundColor: const Color(0xFF08090D),
      ),
      home: const EngineRendererScreen(),
    );
  }
}

/// Layout classes, in the spirit of Material 3 window size classes: a phone in
/// portrait, a tablet or small window, and a full desktop window.
enum _LayoutSize { compact, medium, expanded }

class EngineRendererScreen extends StatefulWidget {
  const EngineRendererScreen({super.key});

  @override
  State<EngineRendererScreen> createState() => _EngineRendererScreenState();
}

class _EngineRendererScreenState extends State<EngineRendererScreen> {
  bool _showDiagnostics = true;

  @override
  Widget build(BuildContext context) {
    final media = MediaQuery.of(context);
    // Respect notches, gesture bars and status bars.
    final safe = media.padding;

    return Scaffold(
      body: LayoutBuilder(
        builder: (context, constraints) {
          final width = constraints.maxWidth;
          final size = width < 600
              ? _LayoutSize.compact
              : width < 1000
                  ? _LayoutSize.medium
                  : _LayoutSize.expanded;
          final compact = size == _LayoutSize.compact;
          final margin = compact ? 10.0 : 16.0;
          final top = safe.top + (compact ? 8 : 20);
          final bottom = safe.bottom + (compact ? 10 : 20);

          final diagnostics = _showDiagnostics
              ? MonitoringOverlay(
                  onClose: () => setState(() => _showDiagnostics = false),
                  compact: compact,
                )
              : null;

          if (size == _LayoutSize.expanded) {
            // Desktop / wide window: the four-corner layout.
            return Stack(
              children: [
                const Positioned.fill(child: EngineRendererView()),
                Positioned(
                  left: margin + safe.left,
                  top: top,
                  child: ConstrainedBox(
                    constraints: const BoxConstraints(maxWidth: 320),
                    child: const _TitleCard(compact: false),
                  ),
                ),
                Positioned(
                  left: margin + safe.left,
                  bottom: bottom,
                  child: ConstrainedBox(
                    constraints: const BoxConstraints(maxWidth: 340),
                    child: const EngineControlsPanel(compact: false),
                  ),
                ),
                Positioned(right: margin + safe.right, bottom: bottom, child: const CameraControls(compact: false)),
                if (diagnostics != null)
                  Positioned(
                    right: margin + safe.right,
                    top: top,
                    child: ConstrainedBox(
                      constraints: const BoxConstraints(maxWidth: 330),
                      child: diagnostics,
                    ),
                  ),
                if (!_showDiagnostics) _diagnosticsToggle(margin, safe, top),
              ],
            );
          }

          if (size == _LayoutSize.medium) {
            return Stack(
              children: [
                const Positioned.fill(child: EngineRendererView()),
                Positioned(
                  left: margin + safe.left,
                  top: top,
                  child: ConstrainedBox(
                    constraints: const BoxConstraints(maxWidth: 280),
                    child: const _TitleCard(compact: true),
                  ),
                ),
                Positioned(
                  left: margin + safe.left,
                  bottom: bottom,
                  child: ConstrainedBox(
                    constraints: const BoxConstraints(maxWidth: 330),
                    child: const EngineControlsPanel(compact: false),
                  ),
                ),
                Positioned(right: margin + safe.right, bottom: bottom, child: const CameraControls(compact: false)),
                if (diagnostics != null)
                  Positioned(
                    right: margin + safe.right,
                    top: top,
                    child: ConstrainedBox(
                      constraints: const BoxConstraints(maxWidth: 300),
                      child: diagnostics,
                    ),
                  ),
                if (!_showDiagnostics) _diagnosticsToggle(margin, safe, top),
              ],
            );
          }

          // Phone: the viewport is the hero. Controls dock into a bottom panel
          // that spans the width, the camera buttons float above it, and the
          // title collapses to one line.
          return Stack(
            children: [
              const Positioned.fill(child: EngineRendererView()),
              Positioned(
                left: margin + safe.left,
                right: margin + safe.right,
                top: top,
                child: const Align(
                  alignment: Alignment.centerLeft,
                  child: _TitleCard(compact: true),
                ),
              ),
              Positioned(
                left: 0,
                right: 0,
                bottom: 0,
                child: _BottomDock(
                  safeBottom: safe.bottom,
                  child: EngineControlsPanel(compact: true),
                ),
              ),
              Positioned(
                right: margin + safe.right,
                bottom: _BottomDock.height(safe.bottom) + 12,
                child: const CameraControls(compact: true),
              ),
              if (diagnostics != null)
                Positioned(
                  left: margin + safe.left,
                  right: margin + safe.right,
                  top: top + 44,
                  child: diagnostics,
                ),
              if (!_showDiagnostics) _diagnosticsToggle(margin, safe, top),
            ],
          );
        },
      ),
    );
  }

  Widget _diagnosticsToggle(double margin, EdgeInsets safe, double top) {
    return Positioned(
      right: margin + safe.right,
      top: top,
      child: FloatingActionButton.small(
        heroTag: 'monitoring-toggle',
        backgroundColor: Colors.black.withOpacity(0.65),
        onPressed: () => setState(() => _showDiagnostics = true),
        child: const Icon(Icons.monitor_heart_outlined),
      ),
    );
  }
}

/// The phone bottom dock: a translucent bar the controls panel sits in, so the
/// panel reads as part of the chrome rather than a floating card over the model.
class _BottomDock extends StatelessWidget {
  const _BottomDock({required this.child, required this.safeBottom});

  final Widget child;
  final double safeBottom;

  static double height(double safeBottom) => 252 + safeBottom;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: EdgeInsets.fromLTRB(10, 10, 10, 10 + safeBottom),
      decoration: BoxDecoration(
        color: Colors.black.withOpacity(0.55),
        border: const Border(top: BorderSide(color: Colors.white12)),
      ),
      child: child,
    );
  }
}

class _TitleCard extends StatelessWidget {
  const _TitleCard({required this.compact});

  final bool compact;

  @override
  Widget build(BuildContext context) {
    return DecoratedBox(
      decoration: BoxDecoration(
        color: Colors.black.withOpacity(0.35),
        borderRadius: BorderRadius.circular(12),
      ),
      child: Padding(
        padding: EdgeInsets.all(compact ? 10 : 12),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          mainAxisSize: MainAxisSize.min,
          children: [
            Text(
              compact ? 'CylinderWorks' : 'CylinderWorks Renderer Prototype',
              style: TextStyle(fontSize: compact ? 14 : 16, fontWeight: FontWeight.bold),
            ),
            if (!compact) ...[
              const SizedBox(height: 8),
              const Text('• Drag: rotate view'),
              const Text('• Two fingers: move object'),
              const Text('• Pinch or +/-: zoom'),
            ],
          ],
        ),
      ),
    );
  }
}
