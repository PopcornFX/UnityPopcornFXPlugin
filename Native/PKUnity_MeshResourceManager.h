//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#pragma once

#include <pk_geometrics/include/ge_mesh_resource.h>
#include <pk_kernel/include/kr_resources.h>

__PK_API_BEGIN
//----------------------------------------------------------------------------

// Mesh resources built from Unity meshes rather than read from a .pkmm on disk.
// Managed code converts a Unity Mesh and registers the result before the effect loads.
// Paths it doesn't know (.pkmm for mesh samplers, scene mesh) go to the handler it replaced
class	CUnityResourceHandlerMesh : public IResourceHandler
{
public:
	CUnityResourceHandlerMesh(IResourceHandler *fallback);
	virtual ~CUnityResourceHandlerMesh();

	// Main thread only
	bool			RegisterMesh(const CString &virtualPath, const PResourceMesh &mesh);
	void			UnregisterAll();

	IResourceHandler	*Fallback() const { return m_Fallback; }

	virtual void	*Load(	const CResourceManager	*resourceManager,
							u32						resourceTypeID,
							const CString			&resourcePath,
							bool					pathNotVirtual,
							const SResourceLoadCtl	&loadCtl,
							CMessageStream			&loadReport,
							SAsyncLoadStatus		*asyncLoadStatus) override;

	virtual void	*Load(	const CResourceManager	*resourceManager,
							u32						resourceTypeID,
							const CFilePackPath		&resourcePath,
							const SResourceLoadCtl	&loadCtl,
							CMessageStream			&loadReport,
							SAsyncLoadStatus		*asyncLoadStatus) override;

	virtual void	Unload(	const CResourceManager	*resourceManager,
							u32						resourceTypeID,
							void					*resource) override;

	virtual void	AppendDependencies(	const CResourceManager	*resourceManager,
										u32						resourceTypeID,
										void					*resource,
										TArray<CString>			&outResourcePaths) const override;

	virtual void	AppendDependencies(	const CResourceManager	*resourceManager,
										u32						resourceTypeID,
										const CString			&resourcePath,
										bool					pathNotVirtual,
										TArray<CString>			&outResourcePaths) const override;

	virtual void	AppendDependencies(	const CResourceManager	*resourceManager,
										u32						resourceTypeID,
										const CFilePackPath		&resourcePath,
										TArray<CString>			&outResourcePaths) const override;

	virtual void	BroadcastResourceChanged(const CResourceManager *resourceManager, const CFilePackPath &resourcePath) override;

private:
	static CString						_MeshKey(const CString &path);
	PResourceMesh						_FindMesh(const CString &path) const;

	IResourceHandler					*m_Fallback;
	mutable Threads::CCriticalSection	m_Lock;
	THashMap<PResourceMesh, CString>	m_Meshes;
	TArray<PResourceMesh>				m_Served;	// Kept alive until the resource manager unloads them, even after UnregisterAll
};

//----------------------------------------------------------------------------
__PK_API_END
