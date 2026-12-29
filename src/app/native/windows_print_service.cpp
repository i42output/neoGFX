// windows_print_service.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
  
  This program is free software: you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
  
  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
  
  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <map>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winspool.h>
#include <objbase.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dwrite.h>
#include <prntvpt.h>
#include <documenttarget.h>
#include <wincodec.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include "windows_print_service.hpp"

#ifdef _MSC_VER
#pragma comment(lib, "winspool.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "prntvpt.lib")
#pragma comment(lib, "shlwapi.lib")
#endif

namespace neogfx::native::windows
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        std::wstring to_wide(std::string const& aText)
        {
            std::wstring result(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), nullptr, 0)), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), result.data(), static_cast<int>(result.size()));
            return result;
        }

        std::string to_utf8(wchar_t const* aText)
        {
            if (aText == nullptr)
                return {};
            auto const length = static_cast<int>(std::wcslen(aText));
            std::string result(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, aText, length, nullptr, 0, nullptr, nullptr)), '\0');
            ::WideCharToMultiByte(CP_UTF8, 0, aText, length, result.data(), static_cast<int>(result.size()), nullptr, nullptr);
            return result;
        }

        void check(HRESULT aResult, char const* aWhat)
        {
            if (FAILED(aResult))
                throw i_print_service::print_error{ std::string{ aWhat } + " (error " + std::to_string(static_cast<unsigned long>(aResult)) + ")" };
        }

        std::wstring default_printer()
        {
            DWORD length = 0;
            ::GetDefaultPrinterW(nullptr, &length);
            std::wstring result(length, L'\0');
            if (length == 0 || !::GetDefaultPrinterW(result.data(), &length))
                return {};
            result.resize(std::wcslen(result.c_str()));
            return result;
        }

        // Font files from memory. (DirectWrite has its own way to do this, but only if it's built for Windows 10; these live as long as
        // the job that they are part of, whatever DirectWrite does with its references to them.)
        class font_stream : public IDWriteFontFileStream
        {
        public:
            font_stream(void const* aData, std::size_t aSize) :
                iData{ static_cast<std::uint8_t const*>(aData) }, iSize{ aSize }
            {
            }
        public:
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID aId, void** aResult) override
            {
                bool const known = (aId == __uuidof(IUnknown) || aId == __uuidof(IDWriteFontFileStream));
                *aResult = (known ? this : nullptr);
                return known ? S_OK : E_NOINTERFACE;
            }
            ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
            ULONG STDMETHODCALLTYPE Release() override { return 1; }
            HRESULT STDMETHODCALLTYPE ReadFileFragment(void const** aStart, UINT64 aOffset, UINT64 aSize, void** aContext) override
            {
                *aStart = nullptr;
                *aContext = nullptr;
                if (aOffset > iSize || aSize > iSize - aOffset)
                    return E_FAIL;
                *aStart = iData + aOffset;
                return S_OK;
            }
            void STDMETHODCALLTYPE ReleaseFileFragment(void*) override {}
            HRESULT STDMETHODCALLTYPE GetFileSize(UINT64* aSize) override
            {
                *aSize = iSize;
                return S_OK;
            }
            HRESULT STDMETHODCALLTYPE GetLastWriteTime(UINT64* aTime) override
            {
                *aTime = 0;
                return S_OK;
            }
        private:
            std::uint8_t const* iData;
            std::size_t iSize;
        };

        class font_loader : public IDWriteFontFileLoader
        {
        public:
            // (a font's key is where its data is)
            void add(void const* aData, std::size_t aSize) { iStreams.try_emplace(aData, std::make_unique<font_stream>(aData, aSize)); }
        public:
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID aId, void** aResult) override
            {
                bool const known = (aId == __uuidof(IUnknown) || aId == __uuidof(IDWriteFontFileLoader));
                *aResult = (known ? this : nullptr);
                return known ? S_OK : E_NOINTERFACE;
            }
            ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
            ULONG STDMETHODCALLTYPE Release() override { return 1; }
            HRESULT STDMETHODCALLTYPE CreateStreamFromKey(void const* aKey, UINT32 aKeySize, IDWriteFontFileStream** aResult) override
            {
                *aResult = nullptr;
                void const* data = nullptr;
                if (aKeySize != sizeof(data))
                    return E_INVALIDARG;
                std::memcpy(&data, aKey, sizeof(data));
                auto const existing = iStreams.find(data);
                if (existing == iStreams.end())
                    return E_FAIL;
                *aResult = existing->second.get();
                return S_OK;
            }
        private:
            std::map<void const*, std::unique_ptr<font_stream>> iStreams;
        };

        std::vector<std::uint8_t> device_mode(std::wstring const& aPrinter, print_settings const& aSettings)
        {
            HANDLE printer = nullptr;
            if (!::OpenPrinterW(const_cast<wchar_t*>(aPrinter.c_str()), &printer, nullptr))
                throw i_print_service::print_error{ "can't open the printer" };
            struct closer { HANDLE printer; ~closer() { ::ClosePrinter(printer); } } const cleanup{ printer };
            auto const name = const_cast<wchar_t*>(aPrinter.c_str());
            auto const size = ::DocumentPropertiesW(nullptr, printer, name, nullptr, nullptr, 0);
            if (size < static_cast<LONG>(sizeof(DEVMODEW)))
                throw i_print_service::print_error{ "can't get the printer's settings" };
            std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
            auto& mode = *reinterpret_cast<DEVMODEW*>(result.data());
            if (::DocumentPropertiesW(nullptr, printer, name, &mode, nullptr, DM_OUT_BUFFER) != IDOK)
                throw i_print_service::print_error{ "can't get the printer's settings" };
            mode.dmFields |= DM_ORIENTATION | DM_COPIES | DM_COLOR | DM_DUPLEX;
            mode.dmOrientation = (aSettings.orientation == page_orientation::Portrait ? DMORIENT_PORTRAIT : DMORIENT_LANDSCAPE);
            mode.dmCopies = static_cast<short>(aSettings.copies);
            mode.dmColor = (aSettings.color ? DMCOLOR_COLOR : DMCOLOR_MONOCHROME);
            mode.dmDuplex = (aSettings.sides == print_sides::One ? DMDUP_SIMPLEX : aSettings.sides == print_sides::TwoLongEdge ? DMDUP_VERTICAL : DMDUP_HORIZONTAL);
            // the printer's own name for the paper, if it has a paper of that size (within a millimetre), else a custom size
            auto const wanted = aSettings.paper.extents;
            auto const papers = [&](WORD aCapability, wchar_t* aResult) { return ::DeviceCapabilitiesW(name, nullptr, aCapability, aResult, nullptr); };
            bool found = false;
            if (auto const count = papers(DC_PAPERS, nullptr); count > 0 && papers(DC_PAPERSIZE, nullptr) == count)
            {
                std::vector<WORD> ids(static_cast<std::size_t>(count));
                std::vector<POINT> extents(static_cast<std::size_t>(count));
                papers(DC_PAPERS, reinterpret_cast<wchar_t*>(ids.data()));
                papers(DC_PAPERSIZE, reinterpret_cast<wchar_t*>(extents.data()));
                for (std::size_t i = 0; i < ids.size() && !found; ++i)
                    if (std::abs(extents[i].x / 10.0 - wanted.cx) <= 1.0 && std::abs(extents[i].y / 10.0 - wanted.cy) <= 1.0)
                    {
                        mode.dmPaperSize = static_cast<short>(ids[i]);
                        mode.dmFields = (mode.dmFields | DM_PAPERSIZE) & ~static_cast<DWORD>(DM_PAPERLENGTH | DM_PAPERWIDTH | DM_FORMNAME);
                        found = true;
                    }
            }
            if (!found)
            {
                mode.dmPaperSize = 0;
                mode.dmPaperWidth = static_cast<short>(std::round(wanted.cx * 10.0));
                mode.dmPaperLength = static_cast<short>(std::round(wanted.cy * 10.0));
                mode.dmFields = (mode.dmFields | DM_PAPERLENGTH | DM_PAPERWIDTH) & ~static_cast<DWORD>(DM_PAPERSIZE | DM_FORMNAME);
            }
            // (the driver makes sense of the combination)
            ::DocumentPropertiesW(nullptr, printer, name, &mode, &mode, DM_IN_BUFFER | DM_OUT_BUFFER);
            return result;
        }

        class print_job : public i_print_job
        {
        public:
            explicit print_job(print_settings const& aSettings) :
                iSettings{ aSettings }, iScale{ 96.0f / static_cast<float>(aSettings.resolution) } // (Direct2D prints in 96ths of an inch)
            {
                auto const printer = (aSettings.printer.empty() ? default_printer() : to_wide(aSettings.printer));
                if (printer.empty())
                    throw i_print_service::print_error{ "there are no printers" };
                iComInitialized = SUCCEEDED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); // (it's usual for this to have been done already)

                D3D_FEATURE_LEVEL level;
                UINT const flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
                if (FAILED(::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &iD3dDevice, &level, nullptr)))
                    check(::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &iD3dDevice, &level, nullptr), "can't use Direct3D");
                ComPtr<IDXGIDevice> dxgiDevice;
                check(iD3dDevice.As(&dxgiDevice), "can't use DXGI");
                D2D1_FACTORY_OPTIONS const options{};
                check(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options, reinterpret_cast<void**>(iFactory.GetAddressOf())), "can't use Direct2D");
                check(iFactory->CreateDevice(dxgiDevice.Get(), &iDevice), "can't use Direct2D");
                check(iDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &iContext), "can't use Direct2D");
                // (isolated: nothing else can be left with a reference to a font once the job has gone)
                check(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(iWriteFactory.GetAddressOf())), "can't use DirectWrite");
                check(iWriteFactory->RegisterFontFileLoader(&iFontLoader), "can't use DirectWrite");
                iFontLoaderRegistered = true;

                // the printer's settings go with the job as a print ticket
                auto mode = device_mode(printer, aSettings);
                ComPtr<IStream> ticket;
                check(::CreateStreamOnHGlobal(nullptr, TRUE, &ticket), "can't make a print ticket");
                HPTPROVIDER provider = nullptr;
                check(::PTOpenProvider(printer.c_str(), 1, &provider), "can't make a print ticket");
                auto const made = ::PTConvertDevModeToPrintTicket(provider, static_cast<ULONG>(mode.size()), reinterpret_cast<DEVMODEW*>(mode.data()), kPTJobScope, ticket.Get());
                ::PTCloseProvider(provider);
                check(made, "can't make a print ticket");
                check(ticket->Seek({}, STREAM_SEEK_SET, nullptr), "can't make a print ticket");
                ComPtr<IPrintDocumentPackageTargetFactory> targetFactory;
                check(::CoCreateInstance(__uuidof(PrintDocumentPackageTargetFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&targetFactory)), "can't start printing");
                auto const title = to_wide(aSettings.title.empty() ? std::string{ "neoGFX" } : aSettings.title);
                check(targetFactory->CreateDocumentPackageTargetForPrintJob(printer.c_str(), title.c_str(), nullptr, ticket.Get(), &iTarget), "can't start printing");
                ComPtr<IWICImagingFactory> imaging;
                check(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging)), "can't start printing");
                D2D1_PRINT_CONTROL_PROPERTIES properties{};
                properties.fontSubset = D2D1_PRINT_FONT_SUBSET_MODE_DEFAULT;
                properties.rasterDPI = static_cast<float>(aSettings.resolution);
                properties.colorSpace = D2D1_COLOR_SPACE_SRGB;
                check(iDevice->CreatePrintControl(imaging.Get(), iTarget.Get(), &properties, &iControl), "can't start printing");
            }
            ~print_job()
            {
                if (!iEnded && iTarget)
                    iTarget->Cancel();
                // (before the font loader and COM go)
                iPage.Reset();
                iControl.Reset();
                iTarget.Reset();
                iContext.Reset();
                iDevice.Reset();
                iFactory.Reset();
                iD3dDevice.Reset();
                iFonts.clear();
                if (iFontLoaderRegistered)
                    iWriteFactory->UnregisterFontFileLoader(&iFontLoader);
                iWriteFactory.Reset();
                if (iComInitialized)
                    ::CoUninitialize();
            }
        public:
            void begin_page() final
            {
                iPage.Reset();
                check(iContext->CreateCommandList(&iPage), "can't make a page");
                iContext->SetTarget(iPage.Get());
                iContext->BeginDraw();
                iContext->SetTransform(D2D1::Matrix3x2F::Scale(iScale, iScale));
            }
            void push_clip(rect const& aRect) final
            {
                iContext->PushAxisAlignedClip(to_rect(aRect), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            }
            void pop_clip() final
            {
                iContext->PopAxisAlignedClip();
            }
            void fill(print_path const& aPath, print_paint const& aPaint) final
            {
                iContext->FillGeometry(geometry(aPath, true).Get(), brush(aPaint).Get());
            }
            void stroke(print_path const& aPath, print_stroke const& aStroke) final
            {
                ComPtr<ID2D1StrokeStyle> style;
                if (!aStroke.dash.empty() && aStroke.width > 0.0)
                {
                    std::vector<float> dash; // (in widths)
                    for (auto const d : aStroke.dash)
                        dash.push_back(static_cast<float>(d / aStroke.width));
                    if (dash.size() % 2 != 0) // (dashes and gaps alternate the second time round)
                    {
                        auto const again = dash;
                        dash.insert(dash.end(), again.begin(), again.end());
                    }
                    auto properties = D2D1::StrokeStyleProperties();
                    properties.dashStyle = D2D1_DASH_STYLE_CUSTOM;
                    check(iFactory->CreateStrokeStyle(properties, dash.data(), static_cast<UINT32>(dash.size()), &style), "can't draw a line");
                }
                iContext->DrawGeometry(geometry(aPath, false).Get(), brush(aStroke.paint).Get(), static_cast<float>(aStroke.width), style.Get());
            }
            void draw_glyphs(print_glyph_run const& aRun) final
            {
                if (aRun.glyphs.empty())
                    return;
                auto const face = font(aRun);
                auto const ink = brush(aRun.ink);
                // (each glyph is placed by its offset from the first, with no advances)
                std::vector<UINT16> indices;
                std::vector<float> advances(aRun.glyphs.size(), 0.0f);
                std::vector<DWRITE_GLYPH_OFFSET> offsets;
                auto const origin = aRun.glyphs.front().origin;
                for (auto const& g : aRun.glyphs)
                {
                    indices.push_back(static_cast<UINT16>(g.index));
                    offsets.push_back({ static_cast<float>(g.origin.x - origin.x), static_cast<float>(origin.y - g.origin.y) }); // (up)
                }
                // the text, and which glyph each of its characters is from, so that it can be copied from what's printed to a file
                std::wstring text;
                std::vector<UINT16> clusters;
                for (std::size_t i = 0; i < aRun.glyphs.size(); ++i)
                {
                    auto const& characters = aRun.glyphs[i].text;
                    for (auto const ch : characters.empty() ? std::u32string{ U'\uFFFD' } : characters)
                    {
                        if (ch >= 0x10000)
                        {
                            text += static_cast<wchar_t>(0xD800 + ((ch - 0x10000) >> 10));
                            text += static_cast<wchar_t>(0xDC00 + ((ch - 0x10000) & 0x3FF));
                            clusters.push_back(static_cast<UINT16>(i));
                        }
                        else
                            text += static_cast<wchar_t>(ch);
                        clusters.push_back(static_cast<UINT16>(i));
                    }
                }
                DWRITE_GLYPH_RUN run{};
                run.fontFace = face.Get();
                run.fontEmSize = static_cast<float>(aRun.emSize);
                run.glyphCount = static_cast<UINT32>(indices.size());
                run.glyphIndices = indices.data();
                run.glyphAdvances = advances.data();
                run.glyphOffsets = offsets.data();
                DWRITE_GLYPH_RUN_DESCRIPTION description{};
                description.localeName = L"";
                description.string = text.c_str();
                description.stringLength = static_cast<UINT32>(text.size());
                description.clusterMap = clusters.data();
                iContext->DrawGlyphRun(D2D1::Point2F(static_cast<float>(origin.x), static_cast<float>(origin.y)), &run, &description, ink.Get(), DWRITE_MEASURING_MODE_NATURAL);
            }
            void draw_image(rect const& aRect, print_image const& aImage) final
            {
                if (aImage.width == 0 || aImage.height == 0 || aImage.pixels.size() < std::size_t{ aImage.width } * aImage.height * 4)
                    return;
                // (a picture can be bigger than the graphics hardware can take, so it's drawn in parts)
                UINT32 const most = std::min<UINT32>(iContext->GetMaximumBitmapSize(), 4096u);
                std::vector<std::uint8_t> pixels;
                for (UINT32 top = 0; top < aImage.height; top += most)
                    for (UINT32 left = 0; left < aImage.width; left += most)
                    {
                        auto const cx = std::min(most, aImage.width - left), cy = std::min(most, aImage.height - top);
                        pixels.clear();
                        pixels.reserve(std::size_t{ cx } * cy * 4);
                        for (UINT32 y = 0; y < cy; ++y)
                            for (UINT32 x = 0; x < cx; ++x)
                            {
                                auto const p = &aImage.pixels[(std::size_t{ top + y } * aImage.width + left + x) * 4];
                                auto const premultiplied = [&](std::uint8_t aValue) { return static_cast<std::uint8_t>((aValue * p[3] + 127) / 255); };
                                pixels.insert(pixels.end(), { premultiplied(p[2]), premultiplied(p[1]), premultiplied(p[0]), p[3] });
                            }
                        ComPtr<ID2D1Bitmap> bitmap;
                        check(iContext->CreateBitmap(D2D1::SizeU(cx, cy), pixels.data(), cx * 4,
                            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &bitmap), "can't draw a picture");
                        auto const sx = aRect.cx / aImage.width, sy = aRect.cy / aImage.height;
                        iContext->DrawBitmap(bitmap.Get(), to_rect(rect{ point{ aRect.x + left * sx, aRect.y + top * sy }, neogfx::size{ cx * sx, cy * sy } }), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    }
            }
            void end_page() final
            {
                check(iContext->EndDraw(), "can't draw a page");
                iContext->SetTarget(nullptr);
                check(iPage->Close(), "can't draw a page");
                auto const extents = iSettings.page_extents();
                check(iControl->AddPage(iPage.Get(), D2D1::SizeF(static_cast<float>(extents.cx / 25.4 * 96.0), static_cast<float>(extents.cy / 25.4 * 96.0)), nullptr), "can't print a page");
            }
            void end() final
            {
                check(iControl->Close(), "can't print");
                iEnded = true;
            }
        private:
            static D2D1_POINT_2F to_point(point const& aPoint) { return D2D1::Point2F(static_cast<float>(aPoint.x), static_cast<float>(aPoint.y)); }
            static D2D1_RECT_F to_rect(rect const& aRect)
            {
                return D2D1::RectF(static_cast<float>(aRect.x), static_cast<float>(aRect.y), static_cast<float>(aRect.x + aRect.cx), static_cast<float>(aRect.y + aRect.cy));
            }
            static D2D1_COLOR_F to_color(color const& aColor)
            {
                return D2D1::ColorF(aColor.red() / 255.0f, aColor.green() / 255.0f, aColor.blue() / 255.0f, aColor.alpha() / 255.0f);
            }
            ComPtr<ID2D1Brush> brush(print_paint const& aPaint)
            {
                if (std::holds_alternative<color>(aPaint))
                {
                    ComPtr<ID2D1SolidColorBrush> result;
                    check(iContext->CreateSolidColorBrush(to_color(std::get<color>(aPaint)), &result), "can't use a colour");
                    return result;
                }
                auto const& g = std::get<print_gradient>(aPaint);
                std::vector<D2D1_GRADIENT_STOP> stops;
                for (auto const& [position, c] : g.stops)
                    stops.push_back({ static_cast<float>(position), to_color(c) });
                ComPtr<ID2D1GradientStopCollection> collection;
                check(static_cast<ID2D1RenderTarget*>(iContext.Get())->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()), D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &collection), "can't use a gradient");
                if (g.radial)
                {
                    auto const radius = static_cast<float>(std::hypot(g.to.x - g.from.x, g.to.y - g.from.y));
                    ComPtr<ID2D1RadialGradientBrush> result;
                    check(iContext->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(to_point(g.from), D2D1::Point2F(), radius, radius), collection.Get(), &result), "can't use a gradient");
                    return result;
                }
                ComPtr<ID2D1LinearGradientBrush> result;
                check(iContext->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(to_point(g.from), to_point(g.to)), collection.Get(), &result), "can't use a gradient");
                return result;
            }
            ComPtr<ID2D1PathGeometry> geometry(print_path const& aPath, bool aFilled)
            {
                ComPtr<ID2D1PathGeometry> result;
                check(iFactory->CreatePathGeometry(reinterpret_cast<ID2D1PathGeometry**>(result.ReleaseAndGetAddressOf())), "can't draw a shape");
                ComPtr<ID2D1GeometrySink> sink;
                check(result->Open(&sink), "can't draw a shape");
                sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
                bool open = false;
                auto const finish = [&](D2D1_FIGURE_END aEnd)
                {
                    if (open)
                        sink->EndFigure(aEnd);
                    open = false;
                };
                for (auto const& s : aPath.segments)
                    switch (s.type)
                    {
                    case print_path::segment::Move:
                        finish(D2D1_FIGURE_END_OPEN);
                        sink->BeginFigure(to_point(s.p[0]), aFilled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
                        open = true;
                        break;
                    case print_path::segment::Line:
                        sink->AddLine(to_point(s.p[0]));
                        break;
                    case print_path::segment::Curve:
                        sink->AddBezier(D2D1::BezierSegment(to_point(s.p[0]), to_point(s.p[1]), to_point(s.p[2])));
                        break;
                    case print_path::segment::Close:
                        finish(D2D1_FIGURE_END_CLOSED);
                        break;
                    }
                finish(D2D1_FIGURE_END_OPEN);
                check(sink->Close(), "can't draw a shape");
                return result;
            }
            ComPtr<IDWriteFontFace> font(print_glyph_run const& aRun)
            {
                auto simulations = DWRITE_FONT_SIMULATIONS_NONE;
                if (aRun.emulatedBold)
                    simulations = static_cast<DWRITE_FONT_SIMULATIONS>(simulations | DWRITE_FONT_SIMULATIONS_BOLD);
                if (aRun.emulatedItalic)
                    simulations = static_cast<DWRITE_FONT_SIMULATIONS>(simulations | DWRITE_FONT_SIMULATIONS_OBLIQUE);
                auto& result = iFonts[{ aRun.fontData, aRun.fontIndex, static_cast<int>(simulations) }];
                if (!result)
                {
                    ComPtr<IDWriteFontFile> file;
                    iFontLoader.add(aRun.fontData, aRun.fontDataSize);
                    check(iWriteFactory->CreateCustomFontFileReference(&aRun.fontData, sizeof(aRun.fontData), &iFontLoader, &file), "can't use a font");
                    BOOL supported = FALSE;
                    DWRITE_FONT_FILE_TYPE fileType;
                    DWRITE_FONT_FACE_TYPE faceType;
                    UINT32 faces = 0;
                    check(file->Analyze(&supported, &fileType, &faceType, &faces), "can't use a font");
                    if (!supported)
                        throw i_print_service::print_error{ "can't print the font " + aRun.fontName };
                    IDWriteFontFile* files[] = { file.Get() };
                    check(iWriteFactory->CreateFontFace(faceType, 1, files, aRun.fontIndex, simulations, &result), "can't use a font");
                }
                return result;
            }
        private:
            print_settings iSettings;
            float iScale;
            bool iComInitialized = false;
            bool iFontLoaderRegistered = false;
            bool iEnded = false;
            ComPtr<ID3D11Device> iD3dDevice;
            ComPtr<ID2D1Factory1> iFactory;
            ComPtr<ID2D1Device> iDevice;
            ComPtr<ID2D1DeviceContext> iContext;
            font_loader iFontLoader; // (outlives everything that uses it)
            ComPtr<IDWriteFactory> iWriteFactory;
            ComPtr<IPrintDocumentPackageTarget> iTarget;
            ComPtr<ID2D1PrintControl> iControl;
            ComPtr<ID2D1CommandList> iPage;
            std::map<std::tuple<void const*, std::uint32_t, int>, ComPtr<IDWriteFontFace>> iFonts;
        };
    }

    std::vector<printer_info> print_service::printers() const
    {
        std::vector<printer_info> result;
        DWORD needed = 0, count = 0;
        DWORD const flags = PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS;
        ::EnumPrintersW(flags, nullptr, 4, nullptr, 0, &needed, &count);
        std::vector<std::uint8_t> buffer(needed);
        if (needed == 0 || !::EnumPrintersW(flags, nullptr, 4, buffer.data(), needed, &needed, &count))
            return result;
        auto const defaultPrinter = default_printer();
        auto const printers = reinterpret_cast<PRINTER_INFO_4W const*>(buffer.data());
        for (DWORD i = 0; i < count; ++i)
        {
            auto const name = printers[i].pPrinterName;
            printer_info info;
            info.id = info.name = to_utf8(name);
            info.isDefault = (defaultPrinter == name);
            info.color = (::DeviceCapabilitiesW(name, nullptr, DC_COLORDEVICE, nullptr, nullptr) == 1);
            info.duplex = (::DeviceCapabilitiesW(name, nullptr, DC_DUPLEX, nullptr, nullptr) == 1);
            // (a paper's name is up to 64 characters, and not necessarily ended)
            if (auto const papers = ::DeviceCapabilitiesW(name, nullptr, DC_PAPERNAMES, nullptr, nullptr); papers > 0 &&
                ::DeviceCapabilitiesW(name, nullptr, DC_PAPERSIZE, nullptr, nullptr) == papers)
            {
                std::vector<wchar_t> names(static_cast<std::size_t>(papers) * 64);
                std::vector<POINT> extents(static_cast<std::size_t>(papers));
                ::DeviceCapabilitiesW(name, nullptr, DC_PAPERNAMES, names.data(), nullptr);
                ::DeviceCapabilitiesW(name, nullptr, DC_PAPERSIZE, reinterpret_cast<wchar_t*>(extents.data()), nullptr);
                for (std::size_t p = 0; p < extents.size(); ++p)
                {
                    std::wstring paperName(&names[p * 64], 64);
                    paperName.resize(std::wcslen(paperName.c_str()));
                    if (extents[p].x > 0 && extents[p].y > 0)
                        info.papers.push_back({ to_utf8(paperName.c_str()), size{ extents[p].x / 10.0, extents[p].y / 10.0 } });
                }
            }
            if (info.papers.empty())
                info.papers = standard_papers();
            result.push_back(std::move(info));
        }
        return result;
    }

    std::unique_ptr<i_print_job> print_service::start_job(print_settings const& aSettings)
    {
        return std::make_unique<print_job>(aSettings);
    }
}

template<> neogfx::i_print_service& services::start_service<neogfx::i_print_service>()
{
    static neogfx::native::windows::print_service sPrintService;
    return sPrintService;
}
