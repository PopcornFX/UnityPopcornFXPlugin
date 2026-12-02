//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#include "precompiled.h"
#include "PKUnity_MeshResourceManager.h"

#include <pk_kernel/include/kr_file_directory_walker.h>

__PK_API_BEGIN

//----------------------------------------------------------------------------

CUnityResourceHandlerMesh::CUnityResourceHandlerMesh(IResourceHandler *fallback)
:	m_Fallback(fallback)
{
}

//----------------------------------------------------------------------------

CUnityResourceHandlerMesh::~CUnityResourceHandlerMesh()
{
}

//----------------------------------------------------------------------------

// static
CString	CUnityResourceHandlerMesh::_MeshKey(const CString &path)
{
	CString	key = CFilePath::StripExtension(path);

	CFilePath::Purify(key);
	key.ToLowercase();
	return key;
}

//----------------------------------------------------------------------------

PResourceMesh	CUnityResourceHandlerMesh::_FindMesh(const CString &path) const
{
	PK_SCOPEDLOCK(m_Lock);
	const PResourceMesh	*entry = m_Meshes.Find(_MeshKey(path));
	return entry != null ? *entry : null;
}

//----------------------------------------------------------------------------

bool	CUnityResourceHandlerMesh::RegisterMesh(const CString &virtualPath, const PResourceMesh &mesh)
{
	PK_ASSERT(CCurrentThread::IsMainThread());
	if (!PK_VERIFY(mesh != null))
		return false;

	const CString	key = _MeshKey(virtualPath);
	if (key.Empty())
		return false;

	PK_SCOPEDLOCK(m_Lock);
	PResourceMesh	*existing = m_Meshes.Find(key);
	if (existing != null)
		*existing = mesh;
	else if (!PK_VERIFY(m_Meshes.Insert(key, mesh) != null))
		return false;
	return true;
}

//----------------------------------------------------------------------------

void	CUnityResourceHandlerMesh::UnregisterAll()
{
	PK_SCOPEDLOCK(m_Lock);
	m_Meshes.Clear();
}

//----------------------------------------------------------------------------

void	*CUnityResourceHandlerMesh::Load(	const CResourceManager	*resourceManager,
											u32						resourceTypeID,
											const CString			&resourcePath,
											bool					pathNotVirtual,
											const SResourceLoadCtl	&loadCtl,
											CMessageStream			&loadReport,
											SAsyncLoadStatus		*asyncLoadStatus)
{
	PK_ASSERT(resourceTypeID == TResourceRouter<CResourceMesh>::ResourceTypeID());

	PResourceMesh	resource = _FindMesh(resourcePath);
	if (resource == null)
	{
		if (m_Fallback != null)
			return m_Fallback->Load(resourceManager, resourceTypeID, resourcePath, pathNotVirtual, loadCtl, loadReport, asyncLoadStatus);
		CLog::Log(PK_WARN, "[PKFX] No Unity mesh registered for \"%s\".", resourcePath.Data());
	}
	else
	{
		PK_SCOPEDLOCK(m_Lock);
		if (!PK_VERIFY(m_Served.PushBack(resource).Valid()))
			return null;
	}

	void	*resourcePtr = resource.Get();
	if (asyncLoadStatus != null)
	{
		asyncLoadStatus->m_Resource = resourcePtr;
		asyncLoadStatus->m_Done = true;
		asyncLoadStatus->m_Progress = 1.0f;
	}
	return resourcePtr;
}

//----------------------------------------------------------------------------

void	*CUnityResourceHandlerMesh::Load(	const CResourceManager	*resourceManager,
											u32						resourceTypeID,
											const CFilePackPath		&resourcePath,
											const SResourceLoadCtl	&loadCtl,
											CMessageStream			&loadReport,
											SAsyncLoadStatus		*asyncLoadStatus)
{
	if (m_Fallback != null && _FindMesh(resourcePath.Path()) == null)
		return m_Fallback->Load(resourceManager, resourceTypeID, resourcePath, loadCtl, loadReport, asyncLoadStatus);
	return Load(resourceManager, resourceTypeID, resourcePath.Path(), false, loadCtl, loadReport, asyncLoadStatus);
}

//----------------------------------------------------------------------------

void	CUnityResourceHandlerMesh::Unload(	const CResourceManager	*resourceManager,
											u32						resourceTypeID,
											void					*resource)
{
	PK_ASSERT(resourceTypeID == TResourceRouter<CResourceMesh>::ResourceTypeID());
	{
		PK_SCOPEDLOCK(m_Lock);
		for (u32 i = 0; i < m_Served.Count(); ++i)
		{
			if (m_Served[i].Get() == resource)
			{
				m_Served.Remove(i);
				return;
			}
		}
	}
	if (m_Fallback != null)
		m_Fallback->Unload(resourceManager, resourceTypeID, resource);
}

//----------------------------------------------------------------------------

void	CUnityResourceHandlerMesh::AppendDependencies(	const CResourceManager	*resourceManager,
														u32						resourceTypeID,
														void					*resource,
														TArray<CString>			&outResourcePaths) const
{
	if (m_Fallback != null)
		m_Fallback->AppendDependencies(resourceManager, resourceTypeID, resource, outResourcePaths);
}

//----------------------------------------------------------------------------

void	CUnityResourceHandlerMesh::AppendDependencies(	const CResourceManager	*resourceManager,
														u32						resourceTypeID,
														const CString			&resourcePath,
														bool					pathNotVirtual,
														TArray<CString>			&outResourcePaths) const
{
	if (m_Fallback != null && _FindMesh(resourcePath) == null)
		m_Fallback->AppendDependencies(resourceManager, resourceTypeID, resourcePath, pathNotVirtual, outResourcePaths);
}

//----------------------------------------------------------------------------

void	CUnityResourceHandlerMesh::AppendDependencies(	const CResourceManager	*resourceManager,
														u32						resourceTypeID,
														const CFilePackPath		&resourcePath,
														TArray<CString>			&outResourcePaths) const
{
	if (m_Fallback != null && _FindMesh(resourcePath.Path()) == null)
		m_Fallback->AppendDependencies(resourceManager, resourceTypeID, resourcePath, outResourcePaths);
}

//----------------------------------------------------------------------------

void	CUnityResourceHandlerMesh::BroadcastResourceChanged(const CResourceManager *resourceManager, const CFilePackPath &resourcePath)
{
	if (m_Fallback != null)
		m_Fallback->BroadcastResourceChanged(resourceManager, resourcePath);
}

//----------------------------------------------------------------------------
__PK_API_END
