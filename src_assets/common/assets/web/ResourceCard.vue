<template>
    <div class="card p-2 mt-4">
        <div class="card-body">
            <h2>{{ $t('resource_card.resources') }}</h2>
            <br>
            <p>{{ $t('resource_card.resources_desc') }}</p>
            <div class="card-group p-4 align-items-center">
                <a class="btn btn-secondary m-1" href="https://github.com/elyska-oss/Soltstlan" target="_blank">
                    <i class="fab fa-fw fa-github"></i> GitHub</a>
                <a class="btn btn-secondary m-1" href="https://github.com/elyska-oss/Soltstlan/blob/master/CONTRIBUTING.md" target="_blank">
                    <i class="fab fa-fw fa-github"></i> Contributing</a>
                <a class="btn btn-secondary m-1" href="https://github.com/elyska-oss/Soltstlan/releases" target="_blank">
                    <i class="fab fa-fw fa-github"></i> Soltstlan Releases</a>
            </div>
        </div>
    </div>
    <!-- Legal -->
    <div class="card p-2 mt-4">
        <div class="card-body">
            <h2>{{ $t('resource_card.legal') }}</h2>
            <br>
            <p>{{ $t('resource_card.legal_desc') }}</p>
            <div class="card-group p-4 align-items-center">
                <a class="btn btn-danger m-1" href="https://github.com/elyska-oss/Soltstlan/blob/master/LICENSE"
                    target="_blank">
                    <i class="fas fa-fw fa-file-alt"></i> {{ $t('resource_card.license') }}</a>
                <a class="btn btn-danger m-1" href="https://github.com/elyska-oss/Soltstlan/blob/master/NOTICE"
                    target="_blank">
                    <i class="fas fa-fw fa-exclamation"></i> {{ $t('resource_card.third_party_notice') }}</a>
            </div>
        </div>
    </div>
</template>
