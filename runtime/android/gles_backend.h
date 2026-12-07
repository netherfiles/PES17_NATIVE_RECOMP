#pragma once
// ============================================================================
// gles_backend.h - Backend grafico real EGL + OpenGL ES 3.2 para Android
//
// Substitui a ausencia de backend que fazia CreateDevice devolver
// D3DERR_NOTAVAILABLE. O backend:
//   * cria um contexto EGL ES3 numa ANativeWindow (SurfaceView) ou pbuffer;
//   * consulta as capacidades REAIS do driver e monta o blob D3DCAPS9;
//   * renderiza num FBO RGBA8 (backbuffer D3D) e apresenta com
//     glBlitFramebuffer + eglSwapBuffers;
//   * suporta perda/recriacao de contexto (eglSwapBuffers falhou, surface
//     destruida) sem derrubar o jogo: reporta D3DERR_DEVICELOST;
//   * registra-se como Win32D3D9Backend, sem depender de Adreno/Turnip.
//
// Em builds de host (sem EGL) todas as funcoes sao honestas: Initialize
// devolve false e Pes17Gles_Backend() devolve nullptr (nada e fingido).
// ============================================================================

#include "win32/d3d9_guest.h"

#include <cstdint>

extern "C" {

// Cria o display/config/contexto EGL e a surface (janela nativa ou pbuffer).
// Retorna false e preenche Pes17Gles_Status() com o erro EGL/GL real.
bool Pes17Gles_Initialize(void* nativeWindow, int width, int height);

// Recria apenas surface/FBO quando a janela muda de tamanho.
bool Pes17Gles_OnSurfaceChanged(void* nativeWindow, int width, int height);

// Surface destruida pelo Android: descarta surface e marca contexto perdido.
void Pes17Gles_OnSurfaceLost();

void Pes17Gles_Shutdown();
bool Pes17Gles_IsReady();

// Registra (uma vez) e devolve o backend. nullptr = sem EGL/GLES real.
const Win32D3D9Backend* Pes17Gles_Backend();

// Ultimo estado/erro legivel (para o diagnostico no app e para logs).
const char* Pes17Gles_Status();

std::uint32_t Pes17Gles_Presents();

// Diagnostico: limpa o backbuffer com uma cor solida e apresenta um frame.
// NAO e conteudo do PES: serve para provar que EGL/GLES/surface funcionam.
bool Pes17Gles_SelfTest(std::uint32_t rgba);

}   // extern "C"
