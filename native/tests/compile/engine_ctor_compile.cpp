// native/tests/compile/engine_ctor_compile.cpp
//
// DMS-05: đây là một BÀI KIỂM TRA BIÊN DỊCH, không phải test chạy được.
// Không có main(), không link — CMake dựng nó thành OBJECT library.
//
// TfliteEngine giữ unique_ptr trỏ tới tflite::FlatBufferModel và
// tflite::Interpreter, hai kiểu chỉ được KHAI BÁO TRƯỚC trong engine.h. Nếu
// constructor nằm inline trong header (`TfliteEngine() = default;`), trình
// biên dịch phải sinh đường dọn dẹp cho các thành viên ngay tại điểm gọi —
// và đường đó cần ~unique_ptr, tức cần sizeof của kiểu chưa đầy đủ. Mọi TU
// gọi make_unique<TfliteEngine>() vỡ, kể cả main.cpp.
//
// Lỗi này chỉ nổ khi DMS_WITH_TFLITE=1, mà host build mặc định để OFF, nên
// nó lọt qua toàn bộ CI cho tới lúc dựng trong AOSP. File này tái hiện đúng
// ngữ cảnh gây lỗi — một TU chỉ nhìn thấy khai báo trước — mà KHÔNG cần
// libtensorflowlite, nên nó gác được trên mọi build host.
#include <memory>

#include "dms/engine.h"

namespace {
// Chỉ cần instantiate là đủ: lỗi xảy ra lúc biên dịch, không lúc chạy.
std::unique_ptr<dms::TfliteEngine> MakeOne() {
  return std::make_unique<dms::TfliteEngine>();
}
// Giữ tham chiếu để trình biên dịch không loại bỏ template chưa dùng.
using MakerFn = std::unique_ptr<dms::TfliteEngine> (*)();
[[maybe_unused]] MakerFn kKeepAlive = &MakeOne;
}  // namespace
