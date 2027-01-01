/* CamStream Virtual Camera — filtro DirectShow x64 puro (zero BaseClasses).
 * Publica "CamStream Bridge Camera" em 1280x720@30 RGB32 lendo de
 * Local\CamStreamBridgeVcamV1 (memoria compartilhada do CamStream Bridge). */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "vcam-ipc.hpp"

#include <atomic>
#include <cstring>
#include <objbase.h>
#include <olectl.h>
#include <strmif.h>
#include <uuids.h>
#include <amvideo.h>
#include <dvdmedia.h>
#include <vfwmsgs.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "strmiids.lib")

namespace {

// {7E5A2C41-8B3F-4D92-A6E1-5C0D8F3B2A19}
static const GUID CLSID_CamStreamVirtualCam = {
	0x7e5a2c41,
	0x8b3f,
	0x4d92,
	{0xa6, 0xe1, 0x5c, 0x0d, 0x8f, 0x3b, 0x2a, 0x19}};

std::atomic<long> gDllRefCount{0};
HMODULE gModule = nullptr;

inline void fillMediaTypeRgb32(AM_MEDIA_TYPE *pmt, VIDEOINFOHEADER *pvi)
{
	std::memset(pvi, 0, sizeof(VIDEOINFOHEADER));
	pvi->AvgTimePerFrame = 10000000LL / bridge::vcam::kVcamFps;
	pvi->dwBitRate = static_cast<DWORD>(bridge::vcam::kVcamFrameBytes) *
			 bridge::vcam::kVcamFps * 8;
	pvi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	pvi->bmiHeader.biWidth = bridge::vcam::kVcamWidth;
	pvi->bmiHeader.biHeight = bridge::vcam::kVcamHeight; // bottom-up DIB
	pvi->bmiHeader.biPlanes = 1;
	pvi->bmiHeader.biBitCount = 32;
	pvi->bmiHeader.biCompression = BI_RGB;
	pvi->bmiHeader.biSizeImage = static_cast<DWORD>(bridge::vcam::kVcamFrameBytes);

	std::memset(pmt, 0, sizeof(AM_MEDIA_TYPE));
	pmt->majortype = MEDIATYPE_Video;
	pmt->subtype = MEDIASUBTYPE_RGB32;
	pmt->bFixedSizeSamples = TRUE;
	pmt->bTemporalCompression = FALSE;
	pmt->lSampleSize = static_cast<ULONG>(bridge::vcam::kVcamFrameBytes);
	pmt->formattype = FORMAT_VideoInfo;
	pmt->cbFormat = sizeof(VIDEOINFOHEADER);
	pmt->pbFormat = reinterpret_cast<BYTE *>(pvi);
}

inline HRESULT copyMediaTypeAlloc(AM_MEDIA_TYPE **ppmt)
{
	if (!ppmt)
		return E_POINTER;
	auto *pmt = static_cast<AM_MEDIA_TYPE *>(
		CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
	auto *pvi = static_cast<VIDEOINFOHEADER *>(
		CoTaskMemAlloc(sizeof(VIDEOINFOHEADER)));
	if (!pmt || !pvi) {
		CoTaskMemFree(pmt);
		CoTaskMemFree(pvi);
		return E_OUTOFMEMORY;
	}
	fillMediaTypeRgb32(pmt, pvi);
	*ppmt = pmt;
	return S_OK;
}

inline void freeMediaTypeFields(AM_MEDIA_TYPE &mt)
{
	if (mt.cbFormat != 0 && mt.pbFormat) {
		CoTaskMemFree(mt.pbFormat);
		mt.cbFormat = 0;
		mt.pbFormat = nullptr;
	}
	if (mt.pUnk) {
		mt.pUnk->Release();
		mt.pUnk = nullptr;
	}
}

class CamStreamFilter;

class CamStreamEnumMediaTypes final : public IEnumMediaTypes {
public:
	explicit CamStreamEnumMediaTypes(ULONG pos = 0) : pos_(pos)
	{
		gDllRefCount.fetch_add(1);
	}
	~CamStreamEnumMediaTypes() { gDllRefCount.fetch_sub(1); }

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
	{
		if (!ppv)
			return E_POINTER;
		if (riid == IID_IUnknown || riid == IID_IEnumMediaTypes) {
			*ppv = static_cast<IEnumMediaTypes *>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG r = --ref_;
		if (r == 0)
			delete this;
		return r;
	}
	HRESULT STDMETHODCALLTYPE Next(ULONG cMediaTypes, AM_MEDIA_TYPE **ppMT,
				       ULONG *pcFetched) override
	{
		if (!ppMT)
			return E_POINTER;
		ULONG fetched = 0;
		while (fetched < cMediaTypes && pos_ < 1) {
			const HRESULT hr = copyMediaTypeAlloc(&ppMT[fetched]);
			if (FAILED(hr))
				return hr;
			++pos_;
			++fetched;
		}
		if (pcFetched)
			*pcFetched = fetched;
		return (fetched == cMediaTypes) ? S_OK : S_FALSE;
	}
	HRESULT STDMETHODCALLTYPE Skip(ULONG cMediaTypes) override
	{
		pos_ += cMediaTypes;
		return (pos_ <= 1) ? S_OK : S_FALSE;
	}
	HRESULT STDMETHODCALLTYPE Reset() override
	{
		pos_ = 0;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE Clone(IEnumMediaTypes **ppEnum) override
	{
		if (!ppEnum)
			return E_POINTER;
		*ppEnum = new CamStreamEnumMediaTypes(pos_);
		return S_OK;
	}

private:
	std::atomic<ULONG> ref_{1};
	ULONG pos_ = 0;
};

class CamStreamPin final : public IPin,
			   public IAMStreamConfig,
			   public IKsPropertySet {
public:
	explicit CamStreamPin(CamStreamFilter *owner) : owner_(owner) {}
	~CamStreamPin() { disconnectInternal(); }

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
	{
		if (!ppv)
			return E_POINTER;
		if (riid == IID_IUnknown || riid == IID_IPin)
			*ppv = static_cast<IPin *>(this);
		else if (riid == IID_IAMStreamConfig)
			*ppv = static_cast<IAMStreamConfig *>(this);
		else if (riid == IID_IKsPropertySet)
			*ppv = static_cast<IKsPropertySet *>(this);
		else {
			*ppv = nullptr;
			return E_NOINTERFACE;
		}
		AddRef();
		return S_OK;
	}
	ULONG STDMETHODCALLTYPE AddRef() override;
	ULONG STDMETHODCALLTYPE Release() override;

	HRESULT STDMETHODCALLTYPE Connect(IPin *pReceivePin,
					  const AM_MEDIA_TYPE *pmt) override
	{
		if (!pReceivePin)
			return E_POINTER;
		if (connectedPin_)
			return VFW_E_ALREADY_CONNECTED;
		if (pmt && pmt->majortype != MEDIATYPE_Video)
			return VFW_E_TYPE_NOT_ACCEPTED;

		VIDEOINFOHEADER vi;
		AM_MEDIA_TYPE mt;
		fillMediaTypeRgb32(&mt, &vi);
		HRESULT hr = pReceivePin->ReceiveConnection(this, &mt);
		if (FAILED(hr))
			return hr;

		IMemInputPin *memPin = nullptr;
		hr = pReceivePin->QueryInterface(
			IID_IMemInputPin, reinterpret_cast<void **>(&memPin));
		if (FAILED(hr)) {
			pReceivePin->Disconnect();
			return hr;
		}
		IMemAllocator *alloc = nullptr;
		memPin->GetAllocator(&alloc);
		if (!alloc) {
			hr = CoCreateInstance(
				CLSID_MemoryAllocator, nullptr,
				CLSCTX_INPROC_SERVER, IID_IMemAllocator,
				reinterpret_cast<void **>(&alloc));
		}
		if (FAILED(hr) || !alloc) {
			memPin->Release();
			pReceivePin->Disconnect();
			return E_FAIL;
		}
		ALLOCATOR_PROPERTIES req{}, actual{};
		req.cBuffers = 2;
		req.cbBuffer = static_cast<long>(bridge::vcam::kVcamFrameBytes);
		req.cbAlign = 1;
		alloc->SetProperties(&req, &actual);
		memPin->NotifyAllocator(alloc, FALSE);

		connectedPin_ = pReceivePin;
		connectedPin_->AddRef();
		memInputPin_ = memPin;
		allocator_ = alloc;
		return S_OK;
	}

	HRESULT STDMETHODCALLTYPE ReceiveConnection(
		IPin *, const AM_MEDIA_TYPE *) override
	{
		return E_UNEXPECTED;
	}
	HRESULT STDMETHODCALLTYPE Disconnect() override
	{
		if (!connectedPin_)
			return S_FALSE;
		disconnectInternal();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE ConnectedTo(IPin **ppPin) override
	{
		if (!ppPin)
			return E_POINTER;
		*ppPin = connectedPin_;
		if (!connectedPin_)
			return VFW_E_NOT_CONNECTED;
		connectedPin_->AddRef();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE ConnectionMediaType(
		AM_MEDIA_TYPE *pmt) override
	{
		if (!pmt)
			return E_POINTER;
		if (!connectedPin_)
			return VFW_E_NOT_CONNECTED;
		auto *pvi = static_cast<VIDEOINFOHEADER *>(
			CoTaskMemAlloc(sizeof(VIDEOINFOHEADER)));
		if (!pvi)
			return E_OUTOFMEMORY;
		fillMediaTypeRgb32(pmt, pvi);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE QueryPinInfo(PIN_INFO *pInfo) override;
	HRESULT STDMETHODCALLTYPE QueryDirection(PIN_DIRECTION *pPinDir) override
	{
		if (!pPinDir)
			return E_POINTER;
		*pPinDir = PINDIR_OUTPUT;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE QueryId(LPWSTR *Id) override
	{
		if (!Id)
			return E_POINTER;
		const wchar_t *kId = L"Output";
		const std::size_t bytes = (wcslen(kId) + 1) * sizeof(wchar_t);
		*Id = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
		if (!*Id)
			return E_OUTOFMEMORY;
		std::memcpy(*Id, kId, bytes);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE QueryAccept(
		const AM_MEDIA_TYPE *pmt) override
	{
		if (!pmt)
			return E_POINTER;
		return (pmt->majortype == MEDIATYPE_Video &&
			(pmt->subtype == MEDIASUBTYPE_RGB32 ||
			 pmt->subtype == GUID_NULL))
			       ? S_OK
			       : S_FALSE;
	}
	HRESULT STDMETHODCALLTYPE EnumMediaTypes(
		IEnumMediaTypes **ppEnum) override
	{
		if (!ppEnum)
			return E_POINTER;
		*ppEnum = new CamStreamEnumMediaTypes(0);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE QueryInternalConnections(
		IPin **, ULONG *) override
	{
		return E_NOTIMPL;
	}
	HRESULT STDMETHODCALLTYPE EndOfStream() override { return S_OK; }
	HRESULT STDMETHODCALLTYPE BeginFlush() override { return S_OK; }
	HRESULT STDMETHODCALLTYPE EndFlush() override { return S_OK; }
	HRESULT STDMETHODCALLTYPE NewSegment(REFERENCE_TIME, REFERENCE_TIME,
					     double) override
	{
		return S_OK;
	}

	// IAMStreamConfig
	HRESULT STDMETHODCALLTYPE SetFormat(AM_MEDIA_TYPE *) override
	{
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE GetFormat(AM_MEDIA_TYPE **ppmt) override
	{
		return copyMediaTypeAlloc(ppmt);
	}
	HRESULT STDMETHODCALLTYPE GetNumberOfCapabilities(int *piCount,
							  int *piSize) override
	{
		if (!piCount || !piSize)
			return E_POINTER;
		*piCount = 1;
		*piSize = sizeof(VIDEO_STREAM_CONFIG_CAPS);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE GetStreamCaps(int iIndex, AM_MEDIA_TYPE **ppmt,
						BYTE *pSCC) override
	{
		if (iIndex != 0 || !ppmt || !pSCC)
			return (iIndex < 0) ? E_INVALIDARG : S_FALSE;
		auto *scc = reinterpret_cast<VIDEO_STREAM_CONFIG_CAPS *>(pSCC);
		std::memset(scc, 0, sizeof(VIDEO_STREAM_CONFIG_CAPS));
		scc->guid = FORMAT_VideoInfo;
		scc->InputSize.cx = bridge::vcam::kVcamWidth;
		scc->InputSize.cy = bridge::vcam::kVcamHeight;
		scc->MinCroppingSize = scc->InputSize;
		scc->MaxCroppingSize = scc->InputSize;
		scc->MinOutputSize = scc->InputSize;
		scc->MaxOutputSize = scc->InputSize;
		scc->MinFrameInterval = 10000000LL / bridge::vcam::kVcamFps;
		scc->MaxFrameInterval = 10000000LL / bridge::vcam::kVcamFps;
		scc->MinBitsPerSecond = static_cast<LONG>(
			bridge::vcam::kVcamFrameBytes * bridge::vcam::kVcamFps * 8);
		scc->MaxBitsPerSecond = scc->MinBitsPerSecond;
		return copyMediaTypeAlloc(ppmt);
	}

	// IKsPropertySet
	HRESULT STDMETHODCALLTYPE Set(REFGUID, DWORD, LPVOID, DWORD, LPVOID,
				      DWORD) override
	{
		return E_NOTIMPL;
	}
	HRESULT STDMETHODCALLTYPE Get(REFGUID guidPropSet, DWORD dwPropID,
				      LPVOID, DWORD, LPVOID pPropData,
				      DWORD cbPropData,
				      DWORD *pcbReturned) override
	{
		if (guidPropSet != AMPROPSETID_Pin || dwPropID != AMPROPERTY_PIN_CATEGORY)
			return E_PROP_SET_UNSUPPORTED;
		if (!pPropData || cbPropData < sizeof(GUID))
			return E_UNEXPECTED;
		*static_cast<GUID *>(pPropData) = PIN_CATEGORY_CAPTURE;
		if (pcbReturned)
			*pcbReturned = sizeof(GUID);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE QuerySupported(REFGUID guidPropSet,
						 DWORD dwPropID,
						 DWORD *pTypeSupport) override
	{
		if (guidPropSet == AMPROPSETID_Pin &&
		    dwPropID == AMPROPERTY_PIN_CATEGORY) {
			if (pTypeSupport)
				*pTypeSupport = KSPROPERTY_SUPPORT_GET;
			return S_OK;
		}
		return E_PROP_SET_UNSUPPORTED;
	}

	void startStreaming()
	{
		if (!connectedPin_ || !memInputPin_ || !allocator_)
			return;
		stopStreaming();
		allocator_->Commit();
		stopFlag_.store(false);
		streamThread_ = std::thread(&CamStreamPin::pushLoop, this);
	}

	void stopStreaming()
	{
		stopFlag_.store(true);
		if (streamThread_.joinable())
			streamThread_.join();
		if (allocator_)
			allocator_->Decommit();
	}

private:
	void disconnectInternal()
	{
		stopStreaming();
		if (allocator_) {
			allocator_->Release();
			allocator_ = nullptr;
		}
		if (memInputPin_) {
			memInputPin_->Release();
			memInputPin_ = nullptr;
		}
		if (connectedPin_) {
			connectedPin_->Release();
			connectedPin_ = nullptr;
		}
	}

	void pushLoop()
	{
		HANDLE hMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE,
					       bridge::vcam::kVcamMappingName);
		bridge::vcam::VcamSharedMemory *shm = nullptr;
		if (hMap) {
			shm = static_cast<bridge::vcam::VcamSharedMemory *>(
				MapViewOfFile(
					hMap, FILE_MAP_ALL_ACCESS, 0, 0,
					sizeof(bridge::vcam::VcamSharedMemory)));
			if (shm && shm->magic == bridge::vcam::kVcamMagic) {
				InterlockedIncrement(&shm->consumerCount);
			}
		}

		const auto period =
			std::chrono::microseconds(1000000 / bridge::vcam::kVcamFps);
		REFERENCE_TIME rtNow = 0;
		const REFERENCE_TIME rtStep = 10000000LL / bridge::vcam::kVcamFps;

		while (!stopFlag_.load(std::memory_order_relaxed)) {
			const auto t0 = std::chrono::steady_clock::now();
			IMediaSample *sample = nullptr;
			if (allocator_ &&
			    SUCCEEDED(allocator_->GetBuffer(&sample, nullptr,
							    nullptr, 0)) &&
			    sample) {
				BYTE *dst = nullptr;
				if (SUCCEEDED(sample->GetPointer(&dst)) && dst) {
					if (!shm) {
						hMap = OpenFileMappingW(
							FILE_MAP_ALL_ACCESS,
							FALSE,
							bridge::vcam::kVcamMappingName);
						if (hMap) {
							shm = static_cast<
								bridge::vcam::VcamSharedMemory *>(
								MapViewOfFile(
									hMap,
									FILE_MAP_ALL_ACCESS,
									0, 0,
									sizeof(bridge::vcam::VcamSharedMemory)));
							if (shm &&
							    shm->magic ==
								    bridge::vcam::kVcamMagic) {
								InterlockedIncrement(
									&shm->consumerCount);
							}
						}
					}

					const bool bridgeActive =
						shm &&
						shm->magic ==
							bridge::vcam::kVcamMagic &&
						InterlockedCompareExchange(
							&shm->active, 0, 0) == 1;
					if (bridgeActive) {
						const long slot =
							InterlockedCompareExchange(
								&shm->writeSlot,
								0, 0) &
							1;
						const std::uint8_t *src =
							shm->pixels[slot];
						// Inverte verticalmente para bottom-up DIB (RGB32)
						for (int y = 0;
						     y < bridge::vcam::kVcamHeight;
						     ++y) {
							const int srcY =
								bridge::vcam::kVcamHeight -
								1 - y;
							std::memcpy(
								dst +
									static_cast<std::size_t>(y) *
										bridge::vcam::kVcamStride,
								src +
									static_cast<std::size_t>(srcY) *
										bridge::vcam::kVcamStride,
								bridge::vcam::kVcamStride);
						}
					} else {
						// Frame escuro #0A0B0D quando Bridge estiver fechado/desligado
						for (std::size_t i = 0;
						     i < bridge::vcam::kVcamFrameBytes;
						     i += 4) {
							dst[i + 0] = 0x0D;
							dst[i + 1] = 0x0B;
							dst[i + 2] = 0x0A;
							dst[i + 3] = 0xFF;
						}
					}

					REFERENCE_TIME rtEnd = rtNow + rtStep;
					sample->SetTime(&rtNow, &rtEnd);
					sample->SetSyncPoint(TRUE);
					sample->SetActualDataLength(static_cast<long>(
						bridge::vcam::kVcamFrameBytes));
					if (memInputPin_)
						memInputPin_->Receive(sample);
					rtNow = rtEnd;
				}
				sample->Release();
			}
			const auto elapsed = std::chrono::steady_clock::now() - t0;
			if (elapsed < period)
				std::this_thread::sleep_for(period - elapsed);
		}

		if (shm) {
			if (shm->magic == bridge::vcam::kVcamMagic) {
				InterlockedDecrement(&shm->consumerCount);
			}
			UnmapViewOfFile(shm);
		}
		if (hMap)
			CloseHandle(hMap);
	}

	CamStreamFilter *owner_ = nullptr;
	IPin *connectedPin_ = nullptr;
	IMemInputPin *memInputPin_ = nullptr;
	IMemAllocator *allocator_ = nullptr;
	std::atomic<bool> stopFlag_{false};
	std::thread streamThread_;
};

class CamStreamEnumPins final : public IEnumPins {
public:
	explicit CamStreamEnumPins(IPin *pin, ULONG pos = 0)
		: pin_(pin), pos_(pos)
	{
		if (pin_)
			pin_->AddRef();
		gDllRefCount.fetch_add(1);
	}
	~CamStreamEnumPins()
	{
		if (pin_)
			pin_->Release();
		gDllRefCount.fetch_sub(1);
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
	{
		if (!ppv)
			return E_POINTER;
		if (riid == IID_IUnknown || riid == IID_IEnumPins) {
			*ppv = static_cast<IEnumPins *>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG r = --ref_;
		if (r == 0)
			delete this;
		return r;
	}
	HRESULT STDMETHODCALLTYPE Next(ULONG cPins, IPin **ppPins,
				       ULONG *pcFetched) override
	{
		if (!ppPins)
			return E_POINTER;
		ULONG fetched = 0;
		while (fetched < cPins && pos_ < 1 && pin_) {
			ppPins[fetched] = pin_;
			pin_->AddRef();
			++pos_;
			++fetched;
		}
		if (pcFetched)
			*pcFetched = fetched;
		return (fetched == cPins) ? S_OK : S_FALSE;
	}
	HRESULT STDMETHODCALLTYPE Skip(ULONG cPins) override
	{
		pos_ += cPins;
		return (pos_ <= 1) ? S_OK : S_FALSE;
	}
	HRESULT STDMETHODCALLTYPE Reset() override
	{
		pos_ = 0;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE Clone(IEnumPins **ppEnum) override
	{
		if (!ppEnum)
			return E_POINTER;
		*ppEnum = new CamStreamEnumPins(pin_, pos_);
		return S_OK;
	}

private:
	std::atomic<ULONG> ref_{1};
	IPin *pin_ = nullptr;
	ULONG pos_ = 0;
};

class CamStreamFilter final : public IBaseFilter, public IAMFilterMiscFlags {
public:
	CamStreamFilter() : pin_(this) { gDllRefCount.fetch_add(1); }
	~CamStreamFilter() { gDllRefCount.fetch_sub(1); }

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
	{
		if (!ppv)
			return E_POINTER;
		if (riid == IID_IUnknown || riid == IID_IPersist ||
		    riid == IID_IMediaFilter || riid == IID_IBaseFilter)
			*ppv = static_cast<IBaseFilter *>(this);
		else if (riid == IID_IAMFilterMiscFlags)
			*ppv = static_cast<IAMFilterMiscFlags *>(this);
		else {
			*ppv = nullptr;
			return E_NOINTERFACE;
		}
		AddRef();
		return S_OK;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG r = --ref_;
		if (r == 0)
			delete this;
		return r;
	}

	HRESULT STDMETHODCALLTYPE GetClassID(CLSID *pClsID) override
	{
		if (!pClsID)
			return E_POINTER;
		*pClsID = CLSID_CamStreamVirtualCam;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE Stop() override
	{
		state_ = State_Stopped;
		pin_.stopStreaming();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE Pause() override
	{
		state_ = State_Paused;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE Run(REFERENCE_TIME) override
	{
		state_ = State_Running;
		pin_.startStreaming();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE GetState(DWORD, FILTER_STATE *pState) override
	{
		if (!pState)
			return E_POINTER;
		*pState = state_;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE SetSyncSource(IReferenceClock *pClock) override
	{
		if (clock_)
			clock_->Release();
		clock_ = pClock;
		if (clock_)
			clock_->AddRef();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE GetSyncSource(IReferenceClock **ppClock) override
	{
		if (!ppClock)
			return E_POINTER;
		*ppClock = clock_;
		if (clock_)
			clock_->AddRef();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE EnumPins(IEnumPins **ppEnum) override
	{
		if (!ppEnum)
			return E_POINTER;
		*ppEnum = new CamStreamEnumPins(&pin_);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE FindPin(LPCWSTR Id, IPin **ppPin) override
	{
		if (!ppPin)
			return E_POINTER;
		if (Id && wcscmp(Id, L"Output") == 0) {
			*ppPin = &pin_;
			pin_.AddRef();
			return S_OK;
		}
		*ppPin = nullptr;
		return VFW_E_NOT_FOUND;
	}
	HRESULT STDMETHODCALLTYPE QueryFilterInfo(FILTER_INFO *pInfo) override
	{
		if (!pInfo)
			return E_POINTER;
		wcsncpy_s(pInfo->achName, bridge::vcam::kVcamDisplayNameW,
			  _TRUNCATE);
		pInfo->pGraph = graph_;
		if (graph_)
			graph_->AddRef();
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE JoinFilterGraph(IFilterGraph *pGraph,
						  LPCWSTR) override
	{
		graph_ = pGraph;
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE QueryVendorInfo(LPWSTR *pVendorInfo) override
	{
		if (!pVendorInfo)
			return E_POINTER;
		*pVendorInfo = nullptr;
		return E_NOTIMPL;
	}
	ULONG STDMETHODCALLTYPE GetMiscFlags() override
	{
		return AM_FILTER_MISC_FLAGS_IS_SOURCE;
	}

private:
	std::atomic<ULONG> ref_{1};
	FILTER_STATE state_ = State_Stopped;
	IReferenceClock *clock_ = nullptr;
	IFilterGraph *graph_ = nullptr;
	CamStreamPin pin_;
};

ULONG STDMETHODCALLTYPE CamStreamPin::AddRef() { return owner_->AddRef(); }
ULONG STDMETHODCALLTYPE CamStreamPin::Release() { return owner_->Release(); }
HRESULT STDMETHODCALLTYPE CamStreamPin::QueryPinInfo(PIN_INFO *pInfo)
{
	if (!pInfo)
		return E_POINTER;
	pInfo->pFilter = owner_;
	owner_->AddRef();
	pInfo->dir = PINDIR_OUTPUT;
	wcsncpy_s(pInfo->achName, L"Capture", _TRUNCATE);
	return S_OK;
}

class CamStreamFactory final : public IClassFactory {
public:
	CamStreamFactory() { gDllRefCount.fetch_add(1); }
	~CamStreamFactory() { gDllRefCount.fetch_sub(1); }

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
	{
		if (!ppv)
			return E_POINTER;
		if (riid == IID_IUnknown || riid == IID_IClassFactory) {
			*ppv = static_cast<IClassFactory *>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG r = --ref_;
		if (r == 0)
			delete this;
		return r;
	}
	HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *pOuter, REFIID riid,
						 void **ppv) override
	{
		if (pOuter)
			return CLASS_E_NOAGGREGATION;
		auto *f = new CamStreamFilter();
		const HRESULT hr = f->QueryInterface(riid, ppv);
		f->Release();
		return hr;
	}
	HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override
	{
		if (fLock)
			gDllRefCount.fetch_add(1);
		else
			gDllRefCount.fetch_sub(1);
		return S_OK;
	}

private:
	std::atomic<ULONG> ref_{1};
};

HRESULT setRegStr(HKEY root, const wchar_t *subKey, const wchar_t *valName,
		  const wchar_t *data)
{
	HKEY hk = nullptr;
	const LONG r = RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_WRITE,
				       nullptr, &hk, nullptr);
	if (r != ERROR_SUCCESS)
		return HRESULT_FROM_WIN32(r);
	const LONG s = RegSetValueExW(
		hk, valName, 0, REG_SZ,
		reinterpret_cast<const BYTE *>(data),
		static_cast<DWORD>((wcslen(data) + 1) * sizeof(wchar_t)));
	RegCloseKey(hk);
	return HRESULT_FROM_WIN32(s);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReason, LPVOID)
{
	if (ulReason == DLL_PROCESS_ATTACH) {
		gModule = hModule;
		DisableThreadLibraryCalls(hModule);
	}
	return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
	if (rclsid != CLSID_CamStreamVirtualCam)
		return CLASS_E_CLASSNOTAVAILABLE;
	auto *factory = new CamStreamFactory();
	const HRESULT hr = factory->QueryInterface(riid, ppv);
	factory->Release();
	return hr;
}

STDAPI DllCanUnloadNow()
{
	return (gDllRefCount.load() == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer()
{
	wchar_t dllPath[MAX_PATH] = {};
	if (!GetModuleFileNameW(gModule, dllPath, MAX_PATH))
		return HRESULT_FROM_WIN32(GetLastError());

	const std::wstring clsidKey =
		std::wstring(L"CLSID\\") + bridge::vcam::kVcamClsidStrW;
	const std::wstring inprocKey = clsidKey + L"\\InprocServer32";
	HRESULT hr = setRegStr(HKEY_CLASSES_ROOT, clsidKey.c_str(), nullptr,
			       bridge::vcam::kVcamDisplayNameW);
	if (FAILED(hr))
		return hr;
	hr = setRegStr(HKEY_CLASSES_ROOT, inprocKey.c_str(), nullptr, dllPath);
	if (FAILED(hr))
		return hr;
	hr = setRegStr(HKEY_CLASSES_ROOT, inprocKey.c_str(), L"ThreadingModel",
		       L"Both");
	if (FAILED(hr))
		return hr;

	// Registro DirectShow na categoria CLSID_VideoInputDeviceCategory
	IFilterMapper2 *fm = nullptr;
	hr = CoCreateInstance(CLSID_FilterMapper2, nullptr, CLSCTX_INPROC_SERVER,
			      IID_IFilterMapper2, reinterpret_cast<void **>(&fm));
	if (SUCCEEDED(hr) && fm) {
		const REGPINTYPES pinTypes = {&MEDIATYPE_Video,
					      &MEDIASUBTYPE_RGB32};
		REGFILTERPINS pinDesc{};
		pinDesc.strName = const_cast<LPWSTR>(L"Output");
		pinDesc.bRendered = FALSE;
		pinDesc.bOutput = TRUE;
		pinDesc.bZero = FALSE;
		pinDesc.bMany = FALSE;
		pinDesc.clsConnectsToFilter = nullptr;
		pinDesc.strConnectsToPin = nullptr;
		pinDesc.nMediaTypes = 1;
		pinDesc.lpMediaType = &pinTypes;

		REGFILTER2 rf2{};
		rf2.dwVersion = 1;
		rf2.dwMerit = MERIT_DO_NOT_USE;
		rf2.cPins = 1;
		rf2.rgPins = &pinDesc;

		hr = fm->RegisterFilter(CLSID_CamStreamVirtualCam,
					bridge::vcam::kVcamDisplayNameW, nullptr,
					&CLSID_VideoInputDeviceCategory, nullptr,
					&rf2);
		fm->Release();
	}
	return hr;
}

STDAPI DllUnregisterServer()
{
	IFilterMapper2 *fm = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_FilterMapper2, nullptr,
				       CLSCTX_INPROC_SERVER, IID_IFilterMapper2,
				       reinterpret_cast<void **>(&fm))) &&
	    fm) {
		fm->UnregisterFilter(&CLSID_VideoInputDeviceCategory, nullptr,
				     CLSID_CamStreamVirtualCam);
		fm->Release();
	}
	const std::wstring clsidKey =
		std::wstring(L"CLSID\\") + bridge::vcam::kVcamClsidStrW;
	RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey.c_str());
	return S_OK;
}
