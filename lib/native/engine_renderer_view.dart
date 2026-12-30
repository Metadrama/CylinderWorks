import 'dart:async';
import 'dart:math' as math;
import 'dart:io' show Platform;

import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';

import '../ui/interaction_mode.dart';

/// True where the native engine renderer can present a viewport.
bool get engineViewportSupported => Platform.isAndroid || Platform.isLinux;

const _kControlsChannel = MethodChannel('engine/controls');
const _kDiagnosticsChannel = MethodChannel('engine/diagnostics');

/// Flutter-side wrapper for the native renderer surface.
///
/// Two backends, one widget:
///   * Android — the renderer draws into a `SurfaceView` hosted by a platform
///     view, and that native view receives raw touches for orbit/pan/zoom.
///   * Linux desktop — there is no surface to hand the GL context, so the host
///     renders offscreen and publishes a pixel buffer as a Flutter texture.
///     Touches arrive as normal Flutter gestures and are forwarded over the
///     `engine/controls` channel.
class EngineRendererView extends StatefulWidget {
  const EngineRendererView({super.key, this.onPartPicked});

  final ValueChanged<int>? onPartPicked;

  @override
  State<EngineRendererView> createState() => _EngineRendererViewState();
}

class _EngineRendererViewState extends State<EngineRendererView> {
  int? _textureId;
  bool _error = false;
  int _lastW = -1, _lastH = -1;

  // Desktop gesture state.
  double _lastScale = 1.0;
  Offset _lastFocal = Offset.zero;
  Offset _lastDrag = Offset.zero;
  Offset _downPos = Offset.zero;
  bool _dragging = false;
  bool _tapCandidate = false;

  @override
  void initState() {
    super.initState();
    if (Platform.isLinux) {
      _fetchTextureId();
    }
  }

  Future<void> _fetchTextureId() async {
    try {
      final id = await _kDiagnosticsChannel.invokeMethod<int>('getTextureId');
      if (!mounted) return;
      setState(() {
        _textureId = (id ?? 0) > 0 ? id : null;
        _error = (id ?? 0) <= 0;
      });
    } on MissingPluginException {
      if (!mounted) return;
      setState(() => _error = true);
    } catch (_) {
      if (!mounted) return;
      setState(() => _error = true);
    }
  }

  void _reportSize(Size size) {
    // Physical pixels: the host rasterises against the display's real grid, so
    // the adaptive-resolution budget is in device pixels on every platform.
    final dpr = View.of(context).devicePixelRatio;
    final w = (size.width * dpr).round();
    final h = (size.height * dpr).round();
    if (w <= 0 || h <= 0 || (w == _lastW && h == _lastH)) return;
    _lastW = w;
    _lastH = h;
    _kControlsChannel.invokeMethod('setViewSize', {'width': w, 'height': h}).catchError((_) {});
  }

  void _send(String method, Map<String, Object?> args) {
    _kControlsChannel.invokeMethod(method, args).catchError((_) {});
  }

  @override
  Widget build(BuildContext context) {
    if (Platform.isAndroid) {
      return _buildAndroidPlatformView(context);
    }
    if (Platform.isLinux) {
      return _buildTextureView(context);
    }
    return const Center(
      child: Padding(
        padding: EdgeInsets.all(24),
        child: Text(
          'The 3D engine viewport is available on Android and Linux desktop.\n'
          'The UI controls still work on any platform.',
          textAlign: TextAlign.center,
        ),
      ),
    );
  }

  // ---- Android: platform view with raw touches ------------------------------

  Widget _buildAndroidPlatformView(BuildContext context) {
    const String viewType = 'engine/renderer';
    const Map<String, dynamic> creationParams = <String, dynamic>{};

    return PlatformViewLink(
      viewType: viewType,
      surfaceFactory: (context, controller) {
        return AndroidViewSurface(
          controller: controller as AndroidViewController,
          // Let the native SurfaceView receive raw touches for orbit/pan/zoom.
          gestureRecognizers: <Factory<OneSequenceGestureRecognizer>>{
            Factory<OneSequenceGestureRecognizer>(() => EagerGestureRecognizer()),
          },
          hitTestBehavior: PlatformViewHitTestBehavior.opaque,
        );
      },
      onCreatePlatformView: (params) {
        return PlatformViewsService.initSurfaceAndroidView(
          id: params.id,
          viewType: viewType,
          layoutDirection: TextDirection.ltr,
          creationParams: creationParams,
          creationParamsCodec: const StandardMessageCodec(),
          onFocus: () {
            params.onFocusChanged(true);
          },
        )
          ..addOnPlatformViewCreatedListener(params.onPlatformViewCreated)
          ..create();
      },
    );
  }

  // ---- Linux desktop: Flutter texture + Flutter gestures --------------------

  Widget _buildTextureView(BuildContext context) {
    if (_error) {
      return const Center(
        child: Text(
          'No offscreen GLES3 context available.\n'
          'Install a GLES3 driver (Mesa) and restart.',
          textAlign: TextAlign.center,
        ),
      );
    }
    final id = _textureId;
    if (id == null) {
      return const Center(child: CircularProgressIndicator());
    }
    return LayoutBuilder(
      builder: (context, constraints) {
        // Report the physical size to the host, which owns the adaptive budget.
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (!mounted) return;
          _reportSize(Size(constraints.maxWidth, constraints.maxHeight));
        });
        return Listener(
          behavior: HitTestBehavior.opaque,
          onPointerDown: (e) {
            _dragging = true;
            _tapCandidate = true;
            _downPos = e.localPosition;
            _lastDrag = e.localPosition;
            _lastFocal = e.localPosition;
          },
          onPointerMove: (e) {
            if (!_dragging) return;
            if (_tapCandidate && (e.localPosition - _downPos).distance > 8.0) {
              _tapCandidate = false;
            }
            final d = e.localPosition - _lastDrag;
            _lastDrag = e.localPosition;
            _lastFocal = e.localPosition;
            if (e.buttons != 0) {
              if (assemblyMoveMode.value) {
                _send('moveAssembly', {'dx': d.dx, 'dy': d.dy});
              } else {
                _send('orbit', {'dx': -d.dx, 'dy': -d.dy});
              }
            }
          },
          onPointerUp: (e) {
            final wasTap = _tapCandidate;
            _dragging = false;
            _tapCandidate = false;
            if (wasTap && constraints.maxWidth > 0 && constraints.maxHeight > 0) {
              final nx = (e.localPosition.dx / constraints.maxWidth).clamp(0.0, 1.0);
              final ny = (e.localPosition.dy / constraints.maxHeight).clamp(0.0, 1.0);
              _kControlsChannel.invokeMethod<int>('pickPart', {'nx': nx, 'ny': ny}).then((part) {
                if (mounted && part != null) widget.onPartPicked?.call(part);
              }).catchError((_) {});
            }
          },
          onPointerCancel: (_) {
            _dragging = false;
            _tapCandidate = false;
          },
          onPointerSignal: (event) {
            if (event is PointerScrollEvent) {
              final delta = event.scrollDelta.dy > 0 ? -0.28 : 0.28;
              _send('zoom', {'delta': delta});
            }
          },
          child: GestureDetector(
            behavior: HitTestBehavior.opaque,
            onScaleStart: (details) {
              _lastScale = 1.0;
              _lastFocal = details.localFocalPoint;
            },
            onScaleUpdate: (details) {
              if (details.pointerCount >= 2) {
                final scale = details.scale / _lastScale;
                if (scale > 0 && scale != 1.0 && scale.isFinite) {
                  _send('zoom', {'delta': math.log(scale)});
                }
                final focalDelta = details.localFocalPoint - _lastFocal;
                if (focalDelta != Offset.zero) {
                  _send('pan', {'dx': focalDelta.dx, 'dy': focalDelta.dy});
                }
                _lastScale = details.scale;
                _lastFocal = details.localFocalPoint;
              }
            },
            child: Texture(
              filterQuality: FilterQuality.medium,
              textureId: id,
            ),
          ),
        );
      },
    );
  }
}
