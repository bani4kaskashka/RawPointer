// Raw Pointer: tells the native plugin when the game's menu cursor is shown and what it
// is over, and hides the game's drawn cursor while the Windows one stands in for it.

native func RawPointer_Report(owner: ref<IScriptable>, show: Bool, context: CName) -> Void
native func RawPointer_InCharge() -> Bool

@addField(CursorGameController)
private let rawPointerOn: Bool;

@addField(CursorGameController)
private let rawPointerHid: Bool;

// The context to show. Some screens say Hover and never take it back when the cursor
// leaves (inventory buttons), so a hand also needs something clickable under the cursor.
@addMethod(CursorGameController)
private func RawPointerContext() -> CName {
  let c = this.m_currentContext;
  if !Equals(c, n"Hover") && !Equals(c, n"HoldToComplete") && !Equals(c, n"hoverOnHoldToComplete") {
    return c;
  }
  let player = this.GetPlayerControlledObject();
  if !IsDefined(player) {
    return c; // no player to reach the game systems through: trust the screen
  }
  let w = GameInstance.GetUISystem(player.GetGame()).GetInteractableWidgetUnderCursor();
  // "collider" is the drag-to-turn box around V in the inventory: not a button.
  return IsDefined(w) && NotEquals(w.GetName(), n"collider") ? c : n"Default";
}

@addMethod(CursorGameController)
private func RawPointerSync() -> Void {
  // Mouse only: with a gamepad the game's cursor stays as it is.
  this.rawPointerOn = this.m_isCursorVisible
    && Equals(this.m_cursorForDevice, n"mouse")
    && Equals(this.GetCursorType(), n"mouse");
  RawPointer_Report(this, this.rawPointerOn, this.rawPointerOn ? this.RawPointerContext() : this.m_currentContext);
  this.RawPointerHide(this.rawPointerOn && RawPointer_InCharge());
}

// The plugin hands in-world screens back to the game, so this is re-checked as the cursor
// moves.
@addMethod(CursorGameController)
private func RawPointerHide(hide: Bool) -> Void {
  if NotEquals(hide, this.rawPointerHid) {
    this.GetRootWidget().SetOpacity(hide ? 0.0 : 1.0);
    this.rawPointerHid = hide;
  }
}

@wrapMethod(CursorGameController)
protected cb func OnSetCursorPosition(pos: Vector2) -> Bool {
  let r = wrappedMethod(pos);
  if this.rawPointerOn {
    RawPointer_Report(this, true, this.RawPointerContext());
    this.RawPointerHide(RawPointer_InCharge());
  }
  return r;
}

@wrapMethod(CursorGameController)
protected cb func OnSetCursorVisibility(isVisible: Bool) -> Bool {
  let r = wrappedMethod(isVisible);
  this.RawPointerSync();
  return r;
}

@wrapMethod(CursorGameController)
protected cb func OnSetCursorContext(context: CName, data: ref<inkUserData>) -> Bool {
  let r = wrappedMethod(context, data);
  this.RawPointerSync();
  return r;
}

@wrapMethod(CursorGameController)
protected cb func OnSetCursorType(type: CName) -> Bool {
  let r = wrappedMethod(type);
  this.RawPointerSync();
  return r;
}

@wrapMethod(CursorGameController)
protected cb func OnSetCursorForDevice(type: CName) -> Bool {
  let r = wrappedMethod(type);
  this.RawPointerSync();
  return r;
}

@wrapMethod(CursorGameController)
protected cb func OnCursorSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
  let r = wrappedMethod(widget, userData);
  this.RawPointerSync();
  return r;
}

// The game's own cleanup is misspelled (OnUnitialize) and never runs; make sure a closed
// menu never leaves the Windows cursor on.
@addMethod(CursorGameController)
protected cb func OnUninitialize() -> Bool {
  RawPointer_Report(this, false, n"None");
}
