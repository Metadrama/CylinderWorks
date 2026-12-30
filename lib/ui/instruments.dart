import 'package:flutter/material.dart';

/// Amber identifies tools and active selections. Teal denotes running state.
abstract final class InkTone {
  static const bed = Color(0xff0d1013);
  static const panel = Color(0xff14181b);
  static const key = Color(0xff20272c);
  static const edge = Color(0xff374046);
  static const ink = Color(0xfff4f1e9);
  static const muted = Color(0xffbac2c5);
  static const accent = Color(0xffffb653);
  static const selected = Color(0xff3d3020);
  static const running = Color(0xff70dec6);
  static const warning = Color(0xffffc374);
  static const stop = Color(0xffffa79e);
}

const digits = [FontFeature.tabularFigures()];
const keyShape = RoundedRectangleBorder(borderRadius: BorderRadius.all(Radius.circular(7)));
const instrumentStyle = TextStyle(fontFamily: 'monospace', fontFeatures: digits, fontSize: 12);

/// Keep touch targets independent of the available space for the label.
class ConsoleChoice extends StatelessWidget {
  const ConsoleChoice(this.label, {
    required this.selected,
    required this.onPressed,
    super.key,
  });

  final String label;
  final bool selected;
  final VoidCallback? onPressed;

  @override
  Widget build(BuildContext context) {
    return Semantics(
      selected: selected,
      child: TextButton(
        style: TextButton.styleFrom(
          foregroundColor: selected ? InkTone.ink : InkTone.muted,
          backgroundColor: selected ? InkTone.selected : InkTone.panel,
          side: BorderSide(color: selected ? InkTone.muted : InkTone.edge),
          padding: const EdgeInsets.symmetric(horizontal: 7),
          minimumSize: const Size(44, 32),
          tapTargetSize: MaterialTapTargetSize.shrinkWrap,
          visualDensity: VisualDensity.standard,
          shape: keyShape,
          textStyle: const TextStyle(fontSize: 12, fontWeight: FontWeight.w500),
        ),
        onPressed: onPressed,
        child: FittedBox(fit: BoxFit.scaleDown, child: Text(label)),
      ),
    );
  }
}

/// Register behind child controls in the gesture arena. Sliders, numeric reels,
/// throttle and the pressure cursor must never also cause a page change.
class PageSequence extends StatefulWidget {
  const PageSequence({super.key, required this.onStep, required this.child});
  final ValueChanged<int> onStep;
  final Widget child;

  @override
  State<PageSequence> createState() => _PageSequenceState();
}

class _PageSequenceState extends State<PageSequence> {
  double _travel = 0;

  @override
  Widget build(BuildContext context) => GestureDetector(
    behavior: HitTestBehavior.opaque,
    excludeFromSemantics: true,
    onHorizontalDragStart: (_) => _travel = 0,
    onHorizontalDragUpdate: (event) => _travel += event.delta.dx,
    onHorizontalDragEnd: (event) {
      final speed = event.primaryVelocity ?? 0;
      if (_travel.abs() >= 32 || speed.abs() >= 350) {
        widget.onStep((_travel.abs() >= 32 ? _travel : speed) < 0 ? 1 : -1);
      }
    },
    child: widget.child,
  );
}
