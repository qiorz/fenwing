// InputEventForwarder.cpp — 输入事件转发器
//
// 职责:
//   1. 将 OH_NativeXComponent 的触摸/鼠标事件转发到 Gecko nsWindow
//   2. 将 ArkTS 层的鼠标/滚轮事件转发到 Gecko
//
// stage2 当前状态:stub 实现,事件转发逻辑待 nsWindow.cpp
// 的 OnTouchEvent/OnMouseEvent 完善后启用。

#include <cstdint>
#include <ace/xcomponent/native_interface_xcomponent.h>
#include <hilog/log.h>

#undef LOG_DOMAIN
#undef LOG_TAG
#define LOG_DOMAIN 0x0001
#define LOG_TAG "FirefoxInput"

// 预留:触摸事件转发
// void InputEventForwarder::DispatchTouchEvent(OH_NativeXComponent* component, void* window) {
//     OH_NativeXComponent_TouchEvent touchEvent;
//     OH_NativeXComponent_GetTouchEvent(component, window, &touchEvent);
//     OH_LOG_INFO(LOG_APP, "TouchEvent type=%{public}d x=%{public}f y=%{public}f",
//                 touchEvent.type, touchEvent.x, touchEvent.y);
//     // TODO: 转发到 nsWindow::OnTouchEvent(touchEvent.type, touchEvent.x, touchEvent.y, touchEvent.timeStamp)
// }

// 预留:鼠标事件转发
// void InputEventForwarder::DispatchMouseEvent(OH_NativeXComponent* component, void* window) {
//     OH_NativeXComponent_MouseEvent mouseEvent;
//     OH_NativeXComponent_GetMouseEvent(component, window, &mouseEvent);
//     OH_LOG_INFO(LOG_APP, "MouseEvent action=%{public}d x=%{public}f y=%{public}f",
//                 mouseEvent.action, mouseEvent.x, mouseEvent.y);
//     // TODO: 转发到 nsWindow::OnMouseEvent(mouseEvent.action, mouseEvent.x, mouseEvent.y, mouseEvent.timestamp)
// }

// ArkTS 层鼠标事件转发(stub)
// void InputEventForwarder::ForwardMouseMove(float x, float y) {
//     OH_LOG_INFO(LOG_APP, "MouseMove stub x=%{public}f y=%{public}f", x, y);
// }
// void InputEventForwarder::ForwardMouseDown(float x, float y, int32_t button) {
//     OH_LOG_INFO(LOG_APP, "MouseDown stub x=%{public}f y=%{public}f btn=%{public}d", x, y, button);
// }
// void InputEventForwarder::ForwardMouseUp(float x, float y, int32_t button) {
//     OH_LOG_INFO(LOG_APP, "MouseUp stub x=%{public}f y=%{public}f btn=%{public}d", x, y, button);
// }
// void InputEventForwarder::ForwardScroll(float dx, float dy, float x, float y) {
//     OH_LOG_INFO(LOG_APP, "Scroll stub dx=%{public}f dy=%{public}f x=%{public}f y=%{public}f", dx, dy, x, y);
// }
