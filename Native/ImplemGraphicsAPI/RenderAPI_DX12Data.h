//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#pragma once

//-------------------------------------------------------------------------------------

#include "RenderAPI_Data.h"

#if	(PK_BUILD_WITH_D3D12_SUPPORT != 0)

#if	defined(PK_DURANGO)
#	include <d3d12_x.h>
#elif defined(PK_SCARLETT)
#	include <d3d12_xs.h>
#else
#	include <d3d12.h>
#endif // defined(PK_DURANGO)

//-------------------------------------------------------------------------------------

class	CDX12BufferHandles : public CBufferAbstract
{
public:
	ID3D12Resource	*m_D3D12HostVisible[SBufferHandles::HOST_VISIBLE_BUFFER_NUMBER];
	s32				m_D3D12SizeHostVisible[SBufferHandles::HOST_VISIBLE_BUFFER_NUMBER];
	u32				m_D3D12CopySize[SBufferHandles::HOST_VISIBLE_BUFFER_NUMBER];
	u64				m_D3D12FenceHostVisible[SBufferHandles::HOST_VISIBLE_BUFFER_NUMBER];	// Unity frame fence value of the last copy

	void	InitD3D12()
	{
		for (u32 iBuffer = 0; iBuffer < SBufferHandles::HOST_VISIBLE_BUFFER_NUMBER; ++iBuffer)
		{
			m_D3D12HostVisible[iBuffer] = null;
			m_D3D12SizeHostVisible[iBuffer] = -1;
			m_D3D12CopySize[iBuffer] = 0;
			m_D3D12FenceHostVisible[iBuffer] = 0;
		}
	}

	void	RetireHostVisible(u32 iBuffer);

	void	DestroyD3D12();

	CDX12BufferHandles()
	{
		InitD3D12();
	}

	~CDX12BufferHandles() override
	{
		DestroyD3D12();
	}
};

#endif // PK_BUILD_WITH_D3D12_SUPPORT

//-------------------------------------------------------------------------------------
