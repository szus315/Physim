#include "physim/simulation.hpp"

#include <napi.h>

#include <memory>

namespace {

std::unique_ptr<physim::Simulation> g_sim;

physim::Simulation& sim() {
  if (!g_sim) {
    g_sim = std::make_unique<physim::Simulation>();
  }
  return *g_sim;
}

Napi::Value Start(const Napi::CallbackInfo& info) {
  sim().start();
  return info.Env().Undefined();
}

Napi::Value Stop(const Napi::CallbackInfo& info) {
  if (g_sim) {
    g_sim->stop();
  }
  return info.Env().Undefined();
}

Napi::Value SetPaused(const Napi::CallbackInfo& info) {
  sim().setPaused(info[0].As<Napi::Boolean>().Value());
  return info.Env().Undefined();
}

Napi::Value StepOnce(const Napi::CallbackInfo& info) {
  sim().requestSingleStep();
  return info.Env().Undefined();
}

Napi::Value ResetScene(const Napi::CallbackInfo& info) {
  sim().resetScene();
  return info.Env().Undefined();
}

Napi::Value SetParams(const Napi::CallbackInfo& info) {
  const Napi::Object obj = info[0].As<Napi::Object>();
  physim::SimulationParams params;
  params.physicsHz = obj.Get("physicsHz").As<Napi::Number>().FloatValue();
  params.timeScale = obj.Get("timeScale").As<Napi::Number>().FloatValue();
  params.substeps = obj.Get("substeps").As<Napi::Number>().Int32Value();
  params.gravity = obj.Has("gravity") ? obj.Get("gravity").As<Napi::Number>().FloatValue() : physim::kDefaultGravity;
  params.ccd = obj.Has("ccd") ? obj.Get("ccd").As<Napi::Boolean>().Value() : true;
  params.sleeping = obj.Has("sleeping") ? obj.Get("sleeping").As<Napi::Boolean>().Value() : true;
  params.seed = obj.Has("seed") ? obj.Get("seed").As<Napi::Number>().Uint32Value() : physim::kDemoSeed;
  params.workerAuto = obj.Get("workerAuto").As<Napi::Boolean>().Value();
  params.workerCount = obj.Get("workerCount").As<Napi::Number>().Int32Value();
  sim().setParams(params);
  return info.Env().Undefined();
}

Napi::Value PointerDown(const Napi::CallbackInfo& info) {
  sim().pointerDown(info[0].As<Napi::Number>().FloatValue(), info[1].As<Napi::Number>().FloatValue());
  return info.Env().Undefined();
}

Napi::Value PointerMove(const Napi::CallbackInfo& info) {
  sim().pointerMove(info[0].As<Napi::Number>().FloatValue(), info[1].As<Napi::Number>().FloatValue());
  return info.Env().Undefined();
}

Napi::Value PointerUp(const Napi::CallbackInfo& info) {
  sim().pointerUp();
  return info.Env().Undefined();
}

Napi::Value CancelDrag(const Napi::CallbackInfo& info) {
  sim().cancelDrag();
  return info.Env().Undefined();
}

Napi::Buffer<std::uint8_t> bytesToBuffer(Napi::Env env, const std::vector<std::uint8_t>& bytes) {
  Napi::Buffer<std::uint8_t> buffer = Napi::Buffer<std::uint8_t>::Copy(env, bytes.data(), bytes.size());
  return buffer;
}

Napi::Value GetSnapshot(const Napi::CallbackInfo& info) {
  return bytesToBuffer(info.Env(), sim().copySnapshotBytes());
}

Napi::Value GetStaticScene(const Napi::CallbackInfo& info) {
  return bytesToBuffer(info.Env(), sim().copyStaticBytes());
}

Napi::Value GetStaticGeneration(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), sim().staticGeneration());
}

Napi::Value StartVisualSuite(const Napi::CallbackInfo& info) {
  const std::string suite = info.Length() > 0 ? info[0].As<Napi::String>().Utf8Value() : "quick";
  const std::string out = info.Length() > 1 ? info[1].As<Napi::String>().Utf8Value() : "benchmark-results";
  sim().startVisualSuite(suite, out);
  return info.Env().Undefined();
}

Napi::Value GetVisualStatus(const Napi::CallbackInfo& info) {
  return Napi::String::New(info.Env(), sim().visualStatusJson());
}

Napi::Object Init(Napi::Env env, Napi::Object exports) {
  exports.Set("start", Napi::Function::New(env, Start));
  exports.Set("stop", Napi::Function::New(env, Stop));
  exports.Set("setPaused", Napi::Function::New(env, SetPaused));
  exports.Set("stepOnce", Napi::Function::New(env, StepOnce));
  exports.Set("resetScene", Napi::Function::New(env, ResetScene));
  exports.Set("setParams", Napi::Function::New(env, SetParams));
  exports.Set("pointerDown", Napi::Function::New(env, PointerDown));
  exports.Set("pointerMove", Napi::Function::New(env, PointerMove));
  exports.Set("pointerUp", Napi::Function::New(env, PointerUp));
  exports.Set("cancelDrag", Napi::Function::New(env, CancelDrag));
  exports.Set("getSnapshot", Napi::Function::New(env, GetSnapshot));
  exports.Set("getStaticScene", Napi::Function::New(env, GetStaticScene));
  exports.Set("getStaticGeneration", Napi::Function::New(env, GetStaticGeneration));
  exports.Set("startVisualSuite", Napi::Function::New(env, StartVisualSuite));
  exports.Set("getVisualStatus", Napi::Function::New(env, GetVisualStatus));
  return exports;
}

NODE_API_MODULE(physim_native, Init)

}  // namespace
